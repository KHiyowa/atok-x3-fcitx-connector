#define _POSIX_C_SOURCE 200809L
#include "../../src/ipc/wire.h"
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* Silence between complete frames is normal and must not be treated as an I/O
 * timeout. An incomplete header or payload must still fail within the socket
 * receive timeout, and malformed/EOF handling must stay bounded and safe. */
static long now_ms(void)
{
    struct timespec ts;
    assert(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}
static void arm_timeout(int fd)
{
    struct timeval timeout = {.tv_usec = 100000};
    assert(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO,
                      &timeout, sizeof(timeout)) == 0);
}
static void sleep_ms(long ms)
{
    struct timespec delay = {.tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000L};
    nanosleep(&delay, 0);
}
static unsigned char *header(unsigned char *h, uint32_t length, uint32_t type)
{
    wire_put(h, length); wire_put(h + 4, WIRE_VERSION);
    wire_put(h + 8, type); wire_put(h + 12, 1); wire_put(h + 16, 1);
    return h;
}
static void finish_child(pid_t child)
{
    int status;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}
static void original_regression(void)
{
    int fd[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0);
    arm_timeout(fd[0]);
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        close(fd[0]);
        sleep_ms(350);
        assert(wire_send(fd[1], W_STATE, 1, 1, 0, 0) == 1);
        /* Keep the connection open beyond the partial-frame timeout. */
        unsigned char first = 0;
        (void)send(fd[1], &first, 1, MSG_NOSIGNAL);
        sleep_ms(550);
        close(fd[1]);
        _exit(0);
    }
    close(fd[1]);
    wire_message m;
    assert(wire_read(fd[0], &m) == 1);
    assert(m.type == W_STATE && m.request == 1 && m.session == 1);
    wire_free(&m);
    long start = now_ms();
    errno = 0;
    assert(wire_read(fd[0], &m) == -1);
    assert(now_ms() - start < 450);
    assert(errno == EAGAIN || errno == EWOULDBLOCK);
    close(fd[0]);
    finish_child(child);
}
static void idle_between_complete_frames(void)
{
    int fd[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0);
    arm_timeout(fd[0]);
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        close(fd[0]);
        sleep_ms(350);
        if (wire_send(fd[1], W_STATE, 1, 1, 0, 0) < 0) _exit(1);
        /* Longer than SO_RCVTIMEO, but no frame is in progress. */
        sleep_ms(350);
        if (wire_send(fd[1], W_LOOKUP, 2, 1, "abcd", 4) < 0) _exit(1);
        close(fd[1]);
        _exit(0);
    }
    close(fd[1]);
    wire_message m;
    assert(wire_read(fd[0], &m) == 1);
    assert(m.type == W_STATE && m.request == 1);
    wire_free(&m);
    assert(wire_read(fd[0], &m) == 1);
    assert(m.type == W_LOOKUP && m.request == 2 && m.length == 4);
    wire_free(&m);
    assert(wire_read(fd[0], &m) == 0);
    close(fd[0]);
    finish_child(child);
}
static void incomplete_payload(void)
{
    int fd[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0);
    arm_timeout(fd[0]);
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        close(fd[0]);
        unsigned char h[20];
        header(h, 16 + 8, W_STATE);
        if (send(fd[1], h, sizeof(h), MSG_NOSIGNAL) < 0) _exit(1);
        (void)send(fd[1], "abc", 3, MSG_NOSIGNAL);
        sleep_ms(550);
        close(fd[1]);
        _exit(0);
    }
    close(fd[1]);
    wire_message m;
    long start = now_ms();
    errno = 0;
    assert(wire_read(fd[0], &m) == -1);
    assert(now_ms() - start < 450);
    assert(errno == EAGAIN || errno == EWOULDBLOCK);
    close(fd[0]);
    finish_child(child);
}
static void malformed_header(void)
{
    int fd[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0);
    arm_timeout(fd[0]);
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        close(fd[0]);
        unsigned char h[20];
        header(h, 15, W_STATE);
        if (send(fd[1], h, sizeof(h), MSG_NOSIGNAL) < 0) _exit(1);
        sleep_ms(550);
        close(fd[1]);
        _exit(0);
    }
    close(fd[1]);
    wire_message m;
    long start = now_ms();
    errno = 0;
    assert(wire_read(fd[0], &m) == -1);
    assert(now_ms() - start < 450);
    assert(errno == EPROTO);
    close(fd[0]);
    finish_child(child);
}
static void clean_eof(void)
{
    int fd[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0);
    arm_timeout(fd[0]);
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        close(fd[0]);
        close(fd[1]);
        _exit(0);
    }
    close(fd[1]);
    wire_message m;
    long start = now_ms();
    errno = -1;
    assert(wire_read(fd[0], &m) == 0);
    assert(now_ms() - start < 450);
    assert(errno == 0);
    close(fd[0]);
    finish_child(child);
}
static void truncated_payload_eof(void)
{
    for (unsigned bytes = 0; bytes < 2; ++bytes) {
        int fd[2];
        assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0);
        arm_timeout(fd[0]);
        unsigned char h[20];
        header(h, 16 + 4, W_FOCUS);
        assert(write(fd[1], h, sizeof(h)) == (ssize_t)sizeof(h));
        if (bytes) assert(write(fd[1], "x", 1) == 1);
        close(fd[1]);
        wire_message m;
        errno = 0;
        assert(wire_read(fd[0], &m) == -1);
        assert(errno == ECONNRESET);
        assert(m.data == NULL);
        close(fd[0]);
    }
}
int main(void)
{
    alarm(8);
    signal(SIGPIPE, SIG_IGN);
    original_regression();
    idle_between_complete_frames();
    incomplete_payload();
    malformed_header();
    clean_eof();
    truncated_payload_eof();
    return 0;
}
