#include <fcitx-utils/event.h>
#include <cassert>
#include <cerrno>
#include <sys/wait.h>

// Simulate denial of the required pidfd operations before a viewer is spawned.
#define ATOK_DETAIL_TEST_PIDFD_PROBE_FAILURE 1
#include "../../src/fcitx5/detail_bridge.cpp"

int main() {
    fcitx::EventLoop loop;
    atok::DetailBridge bridge(loop);
    assert(atok::safeExecutable("/usr/bin/gnutrue"));
    assert(!bridge.start("/usr/bin/gnutrue", ""));
    assert(!bridge.enabled());
    int status=0;
    errno=0;
    assert(waitpid(-1, &status, WNOHANG)==-1 && errno==ECHILD);
}
