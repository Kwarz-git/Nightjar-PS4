// What the Rust engine needs and the PS4 does not give it as it expects.
//
// The engine is built for FreeBSD. The console's kernel is an older FreeBSD (9), and
// OpenOrbis's C library is musl adapted to it. Each function here covers one place where the
// three disagree. The __wrap_ ones need -Wl,--wrap (see the Makefile).

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "app.h"

int sysctl(const int *name, unsigned int length, void *old, size_t *old_length, const void *value, size_t value_length);
int scePthreadRename(pthread_t thread, const char *name);

// Random bytes: from the kernel (CTL_KERN, KERN_ARND), or else from /dev/urandom, which is the
// one the shadPS4 emulator has. The toolchain's getrandom() only fails.
static int kernel_random(void *buffer, size_t length) {
    static const int name[2] = {1, 37};
    uint8_t *out = buffer;
    int device = -1;
    while (length > 0) {
        size_t chunk = length > 256 ? 256 : length;
        size_t wanted = chunk;
        if (device >= 0 || sysctl(name, 2, out, &chunk, 0, 0) != 0 || chunk != wanted) {
            if (device < 0 && (device = open("/dev/urandom", O_RDONLY)) < 0)
                return -1;
            ssize_t count = read(device, out, wanted);
            if (count <= 0) {
                close(device);
                return -1;
            }
            chunk = (size_t)count;
        }
        out += chunk;
        length -= chunk;
    }
    if (device >= 0)
        close(device);
    return 0;
}

long getrandom(void *buffer, size_t length, unsigned int flags) {
    (void)flags;
    return kernel_random(buffer, length) == 0 ? (long)length : -1;
}

void arc4random_buf(void *buffer, size_t length) {
    // Keys come from here: never go on with bytes that are not random.
    if (kernel_random(buffer, length) != 0)
        __builtin_trap();
}

int pthread_setname_np(pthread_t thread, const char *name) {
    return scePthreadRename(thread, name);
}

// musl orders struct addrinfo as Linux does (ai_addr, ai_canonname); FreeBSD the other way.
int __real_getaddrinfo(const char *, const char *, const struct addrinfo *, struct addrinfo **);

int __wrap_getaddrinfo(const char *host, const char *service, const struct addrinfo *hints,
                       struct addrinfo **result) {
    int code = __real_getaddrinfo(host, service, hints, result);
    if (code != 0)
        return code;
    for (struct addrinfo *entry = *result; entry; entry = entry->ai_next) {
        void *address = entry->ai_addr;
        entry->ai_addr = (void *)entry->ai_canonname;
        entry->ai_canonname = address;
    }
    return 0;
}

// SOCK_CLOEXEC and SOCK_NONBLOCK came with FreeBSD 10. The console runs one program, so
// close-on-exec means nothing here; non-blocking mode is set by the engine separately.
#define NEWER_SOCKET_FLAGS (0x10000000 | 0x20000000)

// Copies of descriptors, made by the app. A copy is a number from COPY_BASE up, which every
// wrapper turns back into the descriptor it stands for; that one is closed only when it and all
// its copies have been. The numbers stay below select()'s limit and above any real descriptor.
#define COPY_BASE 768
#define COPY_COUNT 256

static int copy_of[COPY_COUNT];  // the descriptor plus one; 0 for a free number
static int copies[COPY_BASE];    // live copies of a descriptor
static char left_open[COPY_BASE]; // its own number was closed while copies lived
static char copy_lock;

static void lock(void) {
    while (__atomic_test_and_set(&copy_lock, __ATOMIC_ACQUIRE))
        sched_yield();
}

static void unlock(void) { __atomic_clear(&copy_lock, __ATOMIC_RELEASE); }

int real_fd(int file) {
    if (file >= COPY_BASE && file < COPY_BASE + COPY_COUNT) {
        int of = __atomic_load_n(&copy_of[file - COPY_BASE], __ATOMIC_ACQUIRE);
        if (of != 0)
            return of - 1;
    }
    return file;
}

int copy_fd(int file) {
    file = real_fd(file);
    if (file < 0 || file >= COPY_BASE) {
        errno = EBADF;
        return -1;
    }
    int copy = -1;
    lock();
    for (int i = 0; i < COPY_COUNT && copy < 0; i++) {
        if (copy_of[i] == 0) {
            __atomic_store_n(&copy_of[i], file + 1, __ATOMIC_RELEASE);
            copies[file]++;
            copy = COPY_BASE + i;
        }
    }
    unlock();
    if (copy < 0)
        errno = EMFILE;
    return copy;
}

int __real_close(int);
int close_fd(int file) {
    int closing = file;
    lock();
    if (file >= COPY_BASE && file < COPY_BASE + COPY_COUNT && copy_of[file - COPY_BASE] != 0) {
        int of = copy_of[file - COPY_BASE] - 1;
        __atomic_store_n(&copy_of[file - COPY_BASE], 0, __ATOMIC_RELEASE);
        closing = -1;
        if (--copies[of] == 0 && left_open[of]) {
            left_open[of] = 0;
            closing = of;
        }
    } else if (file >= 0 && file < COPY_BASE && copies[file] > 0) {
        left_open[file] = 1;
        closing = -1;
    }
    unlock();
    return closing < 0 ? 0 : __real_close(closing);
}

// Which sockets were made non-blocking the console's way (see set_nonblocking).
static uint8_t nonblocking[4096 / 8];

static void remember(int file, int on) {
    if (file < 0 || file >= 4096)
        return;
    if (on)
        __atomic_fetch_or(&nonblocking[file / 8], 1 << (file % 8), __ATOMIC_RELAXED);
    else
        __atomic_fetch_and(&nonblocking[file / 8], ~(1 << (file % 8)), __ATOMIC_RELAXED);
}

int __real_socket(int, int, int);
int __wrap_socket(int domain, int type, int protocol) {
    int file = __real_socket(domain, type & ~NEWER_SOCKET_FLAGS, protocol);
    remember(file, 0);
    if (tracing || file < 0)
        report("socket", domain, type, file);
    return file;
}

// A console refuses fcntl(F_SETFL, O_NONBLOCK) on a socket with "permission denied". Its own
// socket option does the same.
#define SO_NBIO 0x1200

static int set_nonblocking(int file, int on) {
    if (setsockopt(file, SOL_SOCKET, SO_NBIO, &on, sizeof on) != 0)
        return -1;
    remember(file, on);
    return 0;
}

// FreeBSD's number, which Rust passes. The toolchain's F_DUPFD_CLOEXEC is Linux's (1030).
#define FREEBSD_F_DUPFD_CLOEXEC 17

int __real_fcntl(int, int, ...);
int __wrap_fcntl(int file, int command, ...) {
    va_list arguments;
    va_start(arguments, command);
    long value = va_arg(arguments, long);
    va_end(arguments);
    file = real_fd(file);

    int code = __real_fcntl(file, command, value);
    // A console does not copy a socket at all: its fcntl answers "invalid argument", and dup
    // and dup2 "operation not permitted". The copy is then made here (see copy_fd).
    if ((command == F_DUPFD || command == FREEBSD_F_DUPFD_CLOEXEC) && code < 0) {
        code = dup(file);
        if (code >= 0 && file >= 0 && file < 4096)
            remember(code, nonblocking[file / 8] & (1 << (file % 8)));
        if (code < 0)
            code = copy_fd(file);
        if (tracing || code < 0)
            report("copy of socket", file, command, code);
        return code;
    }
    if (command == F_GETFL && code >= 0 && file >= 0 && file < 4096 &&
        (nonblocking[file / 8] & (1 << (file % 8))))
        code |= O_NONBLOCK;
    if (tracing)
        report("fcntl", command, value, code);
    if (command == F_SETFL) {
        // The option is what counts when fcntl is refused, and must follow it otherwise.
        int saved = errno;
        if (code < 0 && saved == EACCES)
            return set_nonblocking(file, (value & O_NONBLOCK) != 0);
        if (code == 0 && !(value & O_NONBLOCK) && file >= 0 && file < 4096 &&
            (nonblocking[file / 8] & (1 << (file % 8))))
            return set_nonblocking(file, 0);
        errno = saved;
    }
    if (code < 0)
        report("fcntl", command, value, code);
    return code;
}

// Rust's own sockets use ioctl(FIONBIO) for the same thing.
int __real_ioctl(int, unsigned long, ...);
int __wrap_ioctl(int file, unsigned long request, ...) {
    va_list arguments;
    va_start(arguments, request);
    void *value = va_arg(arguments, void *);
    va_end(arguments);
    file = real_fd(file);

    if (request == 0x8004667eul /* FIONBIO */ && set_nonblocking(file, *(int *)value != 0) == 0)
        return 0;
    return __real_ioctl(file, request, value);
}

int __real_socketpair(int, int, int, int[2]);
int __wrap_socketpair(int domain, int type, int protocol, int pair[2]) {
    return __real_socketpair(domain, type & ~NEWER_SOCKET_FLAGS, protocol, pair);
}

// Rust waits for its locks with an absolute deadline in a struct _umtx_time. FreeBSD 9 knows
// only a relative struct timespec, and would read the deadline as a wait of that length.
struct umtx_time {
    struct timespec timeout;
    uint32_t flags;
    uint32_t clock;
};

int __real__umtx_op(void *, int, unsigned long, void *, void *);
int __wrap__umtx_op(void *object, int operation, unsigned long value, void *size, void *time) {
    enum { WAIT_UINT_PRIVATE = 15, ABSTIME = 1 };
    const struct umtx_time *deadline = time;
    if (operation != WAIT_UINT_PRIVATE || deadline == 0 || (uintptr_t)size != sizeof *deadline ||
        !(deadline->flags & ABSTIME)) {
        int code = __real__umtx_op(object, operation, value, size, time);
        if (code < 0 && errno != ETIMEDOUT && errno != EINTR)
            report("_umtx_op", operation, (long)(uintptr_t)size, code);
        return code;
    }

    struct timespec now, left;
    clock_gettime((clockid_t)deadline->clock, &now);
    left.tv_sec = deadline->timeout.tv_sec - now.tv_sec;
    left.tv_nsec = deadline->timeout.tv_nsec - now.tv_nsec;
    if (left.tv_nsec < 0) {
        left.tv_nsec += 1000000000;
        left.tv_sec -= 1;
    }
    if (left.tv_sec < 0)
        left.tv_sec = left.tv_nsec = 0;
    return __real__umtx_op(object, operation, value, 0, &left);
}

// struct stat. The console fills FreeBSD 9's; Rust reads FreeBSD 12's, with 64-bit device,
// inode and link count.
struct console_stat {
    uint32_t dev, ino;
    uint16_t mode, nlink;
    uint32_t uid, gid, rdev;
    struct timespec atime, mtime, ctime;
    int64_t size, blocks;
    uint32_t blksize, flags, gen;
    int32_t spare;
    struct timespec birthtime;
};

struct engine_stat {
    uint64_t dev, ino, nlink;
    uint16_t mode;
    int16_t padding0;
    uint32_t uid, gid;
    int32_t padding1;
    uint64_t rdev;
    struct timespec atime, mtime, ctime, birthtime;
    int64_t size, blocks;
    int32_t blksize;
    uint32_t flags;
    uint64_t gen, spare[10];
};

_Static_assert(sizeof(struct console_stat) == 120, "FreeBSD 9 struct stat");
_Static_assert(sizeof(struct engine_stat) == 224, "FreeBSD 12 struct stat");

static int convert_stat(int code, const struct console_stat *from, struct engine_stat *to) {
    if (code != 0)
        return code;
    *to = (struct engine_stat){
        .dev = from->dev, .ino = from->ino, .nlink = from->nlink, .mode = from->mode,
        .uid = from->uid, .gid = from->gid, .rdev = from->rdev, .atime = from->atime,
        .mtime = from->mtime, .ctime = from->ctime, .birthtime = from->birthtime,
        .size = from->size, .blocks = from->blocks, .blksize = (int32_t)from->blksize,
        .flags = from->flags, .gen = from->gen,
    };
    return 0;
}

int __real_stat(const char *, struct console_stat *);
int __real_lstat(const char *, struct console_stat *);
int __real_fstat(int, struct console_stat *);

int __wrap_stat(const char *path, struct engine_stat *result) {
    struct console_stat console;
    return convert_stat(__real_stat(path, &console), &console, result);
}

int __wrap_lstat(const char *path, struct engine_stat *result) {
    struct console_stat console;
    return convert_stat(__real_lstat(path, &console), &console, result);
}

int __wrap_fstat(int file, struct engine_stat *result) {
    struct console_stat console;
    return convert_stat(__real_fstat(real_fd(file), &console), &console, result);
}
