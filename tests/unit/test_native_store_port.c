#define _GNU_SOURCE
#include "native_store.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Synthetic scratch only: never connect a real home or product dictionary. */
int main(void) {
    char root[] = "/tmp/atok-store-port-XXXXXX";
    assert(mkdtemp(root));
    assert(chmod(root, 0700) == 0);
    char outside[4096], link[4096], hard[4096];
    snprintf(outside, sizeof(outside), "%s/outside", root);
    int fd = open(outside, O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(fd >= 0 && write(fd, "keep", 4) == 4);
    close(fd);
    snprintf(link, sizeof(link), "%s/link", root);
    assert(symlink(outside, link) == 0);
    snprintf(hard, sizeof(hard), "%s/hard", root);
    assert(linkat(AT_FDCWD, outside, AT_FDCWD, hard, 0) == 0);
    assert(host_native_store(root) == 0);
    assert(host_native_mode());
    struct host_path path;
    assert(host_resolve_path(&path, "/var/lib/iiim/le/atokx3/new", 1) == 0);
    fd = open(path.name, O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(fd >= 0);
    close(fd);
    host_release_path(&path);
    assert(host_resolve_path(&path, "/var/lib/iiim/le/atokx3/../escape", 1) < 0);
    assert(host_resolve_path(&path, "/var/lib/iiim/le/atokx3/link", 1) < 0);
    assert(host_resolve_path(&path, "/var/lib/iiim/le/atokx3/hard", 1) < 0);
    assert(host_resolve_path(&path, "/etc/opt/atokx3/atokx3server.cf", 1) < 0);
    assert(host_resolve_path(&path, "/tmp/not-the-store", 1) < 0);
    assert(host_resolve_path(&path, "/var/lib/iiim/le/atokx3other/new", 1) < 0);
    puts("PASS current-main native store remapping and write boundaries");
    return 0;
}
