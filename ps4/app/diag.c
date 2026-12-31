// Diagnostics while the port is young: every failing system call of the network and file kind
// goes to the log, and a step-by-step connection to the PC is tried before the engine's own.
// The __wrap_ functions need -Wl,--wrap (see the Makefile).
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#include "app.h"

// While set, the calls that succeed are logged too.
int tracing;

void report(const char *what, long first, long second, int code) {
    static int busy, lines;
    int saved = errno;
    // Writing the log makes system calls of its own.
    if (!busy && lines < 400) {
        busy = 1;
        lines++;
        char line[160];
        snprintf(line, sizeof line, "%s(%ld, 0x%lx) = %d, errno %d", what, first, second, code, saved);
        log_line(line);
        busy = 0;
    }
    errno = saved;
}

// EINPROGRESS (36) and EAGAIN (35) are how non-blocking calls say "later".
#define CHECK(call, what, first, second)      \
    int code = (call);                        \
    if (tracing || (code < 0 && errno != 36 && errno != 35)) \
        report(what, first, second, code);    \
    return code

int __real_connect(int, const struct sockaddr *, socklen_t);
int __wrap_connect(int s, const struct sockaddr *address, socklen_t length) {
    s = real_fd(s);
    CHECK(__real_connect(s, address, length), "connect", s, address->sa_family);
}

int __real_bind(int, const struct sockaddr *, socklen_t);
int __wrap_bind(int s, const struct sockaddr *address, socklen_t length) {
    s = real_fd(s);
    CHECK(__real_bind(s, address, length), "bind", s, address->sa_family);
}

int __real_setsockopt(int, int, int, const void *, socklen_t);
int __wrap_setsockopt(int s, int level, int name, const void *value, socklen_t length) {
    s = real_fd(s);
    CHECK(__real_setsockopt(s, level, name, value, length), "setsockopt", level, name);
}

int __real_getsockopt(int, int, int, void *, socklen_t *);
int __wrap_getsockopt(int s, int level, int name, void *value, socklen_t *length) {
    s = real_fd(s);
    int code = __real_getsockopt(s, level, name, value, length);
    if (tracing || code < 0)
        report("getsockopt", name, value && code == 0 ? *(int *)value : 0, code);
    return code;
}

int __real_poll(struct pollfd *, nfds_t, int);
int __wrap_poll(struct pollfd *list, nfds_t count, int milliseconds) {
    struct pollfd real[64];
    if (count > 64) {
        errno = EINVAL;
        return -1;
    }
    for (nfds_t i = 0; i < count; i++) {
        real[i] = list[i];
        real[i].fd = real_fd(list[i].fd);
    }
    int code = __real_poll(real, count, milliseconds);
    for (nfds_t i = 0; i < count; i++)
        list[i].revents = real[i].revents;
    if (tracing || (code < 0 && errno != 36 && errno != 35))
        report("poll", (long)count, milliseconds, code);
    return code;
}

int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...) {
    va_list arguments;
    va_start(arguments, flags);
    int mode = va_arg(arguments, int);
    va_end(arguments);
    int code = __real_open(path, flags, mode);
    if (tracing || code < 0)
        report(path, flags, mode, code);
    return code;
}

int __real_getsockname(int, struct sockaddr *, socklen_t *);
int __wrap_getsockname(int s, struct sockaddr *address, socklen_t *length) {
    s = real_fd(s);
    CHECK(__real_getsockname(s, address, length), "getsockname", s, 0);
}

int __real_getpeername(int, struct sockaddr *, socklen_t *);
int __wrap_getpeername(int s, struct sockaddr *address, socklen_t *length) {
    s = real_fd(s);
    CHECK(__real_getpeername(s, address, length), "getpeername", s, 0);
}

int __real_shutdown(int, int);
int __wrap_shutdown(int s, int how) {
    s = real_fd(s);
    CHECK(__real_shutdown(s, how), "shutdown", s, how);
}

int __real_select(int, fd_set *, fd_set *, fd_set *, struct timeval *);
int __wrap_select(int count, fd_set *read, fd_set *write, fd_set *failed, struct timeval *limit) {
    CHECK(__real_select(count, read, write, failed, limit), "select", count, 0);
}

#define TRANSFER(name, parameters, arguments, first, second) \
    ssize_t __real_##name parameters;                        \
    ssize_t __wrap_##name parameters {                       \
        s = real_fd(s);                                      \
        ssize_t count = __real_##name arguments;             \
        if (tracing || (count < 0 && errno != 35 && errno != 36)) \
            report(#name, first, second, (int)count);        \
        return count;                                        \
    }

TRANSFER(send, (int s, const void *data, size_t length, int flags), (s, data, length, flags), s, flags)
TRANSFER(recv, (int s, void *data, size_t length, int flags), (s, data, length, flags), s, flags)
TRANSFER(sendto, (int s, const void *data, size_t length, int flags, const struct sockaddr *to, socklen_t size),
         (s, data, length, flags, to, size), s, flags)
TRANSFER(recvfrom, (int s, void *data, size_t length, int flags, struct sockaddr *from, socklen_t *size),
         (s, data, length, flags, from, size), s, flags)
TRANSFER(sendmsg, (int s, const struct msghdr *message, int flags), (s, message, flags), s, flags)
TRANSFER(recvmsg, (int s, struct msghdr *message, int flags), (s, message, flags), s, flags)

TRANSFER(read, (int s, void *data, size_t length), (s, data, length), s, (long)length)
TRANSFER(write, (int s, const void *data, size_t length), (s, data, length), s, (long)length)
TRANSFER(writev, (int s, const struct iovec *parts, int parts_count), (s, parts, parts_count), s, parts_count)

int __wrap_close(int s) {
    CHECK(close_fd(s), "close", s, 0);
}

int __real_listen(int, int);
int __wrap_listen(int s, int backlog) {
    CHECK(__real_listen(real_fd(s), backlog), "listen", s, backlog);
}

int __real_sysctl(const int *, unsigned int, void *, size_t *, const void *, size_t);
int __wrap_sysctl(const int *name, unsigned int length, void *old, size_t *old_length, const void *value,
                  size_t value_length) {
    CHECK(__real_sysctl(name, length, old, old_length, value, value_length), "sysctl", name[0], length > 1 ? name[1] : 0);
}

int __real_clock_nanosleep(clockid_t, int, const struct timespec *, struct timespec *);
int __wrap_clock_nanosleep(clockid_t clock, int flags, const struct timespec *time, struct timespec *left) {
    int error = __real_clock_nanosleep(clock, flags, time, left);
    if (error != 0)
        report("clock_nanosleep", clock, flags, error);
    return error;
}

// These two return the error instead of setting errno.
int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attributes, void *(*start)(void *), void *value) {
    int error = __real_pthread_create(thread, attributes, start, value);
    if (error != 0)
        report("pthread_create", error, 0, error);
    return error;
}

int __real_pthread_attr_setstacksize(pthread_attr_t *, size_t);
int __wrap_pthread_attr_setstacksize(pthread_attr_t *attributes, size_t size) {
    int error = __real_pthread_attr_setstacksize(attributes, size);
    if (error != 0)
        report("pthread_attr_setstacksize", error, (long)size, error);
    return error;
}

// One plain connection to the PC's HTTP port, each step logged, failed or not.
void diagnose_network(const char *host) {
    struct sockaddr_in address;
    memset(&address, 0, sizeof address);
    address.sin_len = sizeof address;
    address.sin_family = AF_INET;
    address.sin_port = htons(47989);
    if (inet_pton(AF_INET, host, &address.sin_addr) != 1) {
        log_line("test: host.txt is not an IPv4 address");
        return;
    }
#define STEP(name, call)                                                              \
    do {                                                                              \
        errno = 0;                                                                    \
        long result = (call);                                                         \
        char line[120];                                                               \
        snprintf(line, sizeof line, "test: %s = %ld, errno %d", name, result, errno); \
        log_line(line);                                                               \
    } while (0)

    for (int blocking = 0; blocking <= 1; blocking++) {
        int s;
        STEP(blocking ? "socket (blocking)" : "socket (non-blocking)", s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        if (s < 0)
            continue;
        if (!blocking) {
            int flags;
            STEP("fcntl get", flags = fcntl(s, F_GETFL, 0));
            STEP("fcntl set", fcntl(s, F_SETFL, flags | O_NONBLOCK));
        }
        STEP("connect", connect(s, (struct sockaddr *)&address, sizeof address));
        if (!blocking) {
            struct pollfd wait = {s, POLLOUT, 0};
            STEP("poll", poll(&wait, 1, 3000));
            int error = 0;
            socklen_t length = sizeof error;
            STEP("getsockopt", getsockopt(s, SOL_SOCKET, SO_ERROR, &error, &length));
            STEP("socket error", error);
        }
        close(s);
    }

    // A non-blocking receive must return at once; the time limit keeps a failure from hanging.
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct timeval limit = {2, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    struct sockaddr_in any = {.sin_len = sizeof any, .sin_family = AF_INET};
    bind(s, (struct sockaddr *)&any, sizeof any);
    int flags = fcntl(s, F_GETFL, 0);
    STEP("udp non-blocking", fcntl(s, F_SETFL, flags | O_NONBLOCK));
    time_t before = time(0);
    char byte;
    STEP("udp receive", recv(s, &byte, 1, 0));
    STEP("udp receive seconds", (long)(time(0) - before));

    // The engine copies its sockets.
    int copy;
    STEP("dup", copy = dup(s));
    if (copy >= 0) {
        STEP("receive on the copy", recv(copy, &byte, 1, 0));
        close(copy);
    }
    STEP("copy", copy = fcntl(s, F_DUPFD, 0));
    if (copy >= 0) {
        STEP("receive on the app's copy", recv(copy, &byte, 1, 0));
        close(copy);
        STEP("receive after closing it", recv(s, &byte, 1, 0));
    }
    close(s);
}
