#include <fcitx-utils/event.h>
#include <cassert>
#include <cerrno>
#include <sys/wait.h>

// Force the production resolver to behave as if pidfd_spawn is unavailable.
// A failed detail launch must not spawn a child using a numeric-PID fallback.
#define ATOK_DETAIL_TEST_NO_PIDFD_SPAWN 1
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
