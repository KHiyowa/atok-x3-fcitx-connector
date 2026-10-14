#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int peer_fd(int fd) {
    return fcntl(fd, F_DUPFD, 10);
}

int main(int argc, char **argv) {
    int to_gui[2], to_shim[2], gui_read, gui_write, shim_read, shim_write;
    char read_peer[32], write_peer[32];
    if (argc < 2) {
        fprintf(stderr, "usage: propertyaux-launcher PROGRAM [ARG ...]\n");
        return 2;
    }
    if (pipe(to_gui) < 0 || pipe(to_shim) < 0) {
        perror("pipe");
        return 1;
    }
    gui_read = peer_fd(to_gui[0]);
    shim_write = peer_fd(to_gui[1]);
    shim_read = peer_fd(to_shim[0]);
    gui_write = peer_fd(to_shim[1]);
    if (gui_read < 0 || shim_write < 0 || shim_read < 0 || gui_write < 0) {
        perror("fcntl(F_DUPFD)");
        return 1;
    }
    close(to_gui[0]); close(to_gui[1]);
    close(to_shim[0]); close(to_shim[1]);
    if (dup2(gui_read, 3) < 0 || dup2(gui_write, 4) < 0) {
        perror("dup2");
        return 1;
    }
    /* Keep only the GUI's read/write ends at the documented low descriptors. */
    close(gui_read); close(gui_write);
    snprintf(read_peer, sizeof(read_peer), "%d", shim_write);
    snprintf(write_peer, sizeof(write_peer), "%d", shim_read);
    if (setenv("PAUX_PIPE_READ_PEER", read_peer, 1) < 0 ||
        setenv("PAUX_PIPE_WRITE_PEER", write_peer, 1) < 0) {
        perror("setenv");
        return 1;
    }
    execvp(argv[1], &argv[1]);
    fprintf(stderr, "propertyaux-launcher: exec %s: %s\n", argv[1], strerror(errno));
    return 127;
}
