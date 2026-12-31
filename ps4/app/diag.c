// Diagnostics while the port is young: every failing system call of the network and file kind
// goes to the log, and a step-by-step connection to the PC is tried before the engine's own.
// The __wrap_ functions need -Wl,--wrap (see the Makefile).
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "app.h"

static void report(const char *what, long first, long second, int code) {
    static int busy, lines;
    int saved = errno;
    // Writing the log makes system calls of its own.
    if (!busy && lines < 80) {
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
    if (code < 0 && errno != 36 && errno != 35) \
        report(what, first, second, code);    \
    return code

int __real_connect(int, const struct sockaddr *, socklen_t);
int __wrap_connect(int s, const struct sockaddr *address, socklen_t length) {
    CHECK(__real_connect(s, address, length), "connect", s, address->sa_family);
}

int __real_bind(int, const struct sockaddr *, socklen_t);
int __wrap_bind(int s, const struct sockaddr *address, socklen_t length) {
    CHECK(__real_bind(s, address, length), "bind", s, address->sa_family);
}

int __real_setsockopt(int, int, int, const void *, socklen_t);
int __wrap_setsockopt(int s, int level, int name, const void *value, socklen_t length) {
    CHECK(__real_setsockopt(s, level, name, value, length), "setsockopt", level, name);
}

int __real_getsockopt(int, int, int, void *, socklen_t *);
int __wrap_getsockopt(int s, int level, int name, void *value, socklen_t *length) {
    CHECK(__real_getsockopt(s, level, name, value, length), "getsockopt", level, name);
}

int __real_poll(struct pollfd *, nfds_t, int);
int __wrap_poll(struct pollfd *list, nfds_t count, int milliseconds) {
    CHECK(__real_poll(list, count, milliseconds), "poll", (long)count, milliseconds);
}

int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...) {
    va_list arguments;
    va_start(arguments, flags);
    int mode = va_arg(arguments, int);
    va_end(arguments);
    int code = __real_open(path, flags, mode);
    if (code < 0)
        report(path, flags, mode, code);
    return code;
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
    close(s);
}
