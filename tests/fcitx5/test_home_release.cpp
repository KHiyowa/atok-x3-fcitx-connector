#include "../../src/fcitx5/home_release.h"
#include <cassert>

int main() {
    HomeReleaseGuard guard;
    guard.capture(42);
    assert(guard.consume(42,false,true));
    assert(guard.consume(42,true,false));
    assert(!guard.consume(42,false,false));
    guard.capture(42);
    guard.reset();
    assert(!guard.consume(42,false,false));
    guard.capture(42);
    assert(!guard.consume(42,false,false));
    assert(!guard.consume(42,true,false));
}
