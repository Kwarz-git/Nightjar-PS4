// What the Rust engine needs and the PS4 does not give it as it expects.
//
// The engine is built for FreeBSD. The console's kernel is an older FreeBSD (9), and
// OpenOrbis's C library is musl adapted to it. Each function here covers one place where the
// three disagree. The __wrap_ ones need -Wl,--wrap (see the Makefile).

#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#include <time.h>

int sysctl(const int *name, unsigned int length, void *old, size_t *old_length, const void *value, size_t value_length);
int scePthreadRename(pthread_t thread, const char *name);

// Random bytes from the kernel (CTL_KERN, KERN_ARND). The toolchain's getrandom() only fails.
static int kernel_random(void *buffer, size_t length) {
    static const int name[2] = {1, 37};
    uint8_t *out = buffer;
    while (length > 0) {
        size_t chunk = length > 256 ? 256 : length;
        if (sysctl(name, 2, out, &chunk, 0, 0) != 0 || chunk == 0)
            return -1;
        out += chunk;
        length -= chunk;
    }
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

int __real_socket(int, int, int);
int __wrap_socket(int domain, int type, int protocol) {
    return __real_socket(domain, type & ~NEWER_SOCKET_FLAGS, protocol);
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
        !(deadline->flags & ABSTIME))
        return __real__umtx_op(object, operation, value, size, time);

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
