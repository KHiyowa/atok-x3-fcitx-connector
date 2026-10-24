#include "first_show_gate.h"
#include <cassert>

int main() {
    using atok::detail::FirstShowGate;
    FirstShowGate gate;
    // No first frame at the fallback position while geometry is in flight.
    gate.begin(100, 1000);
    assert(gate.pending());
    assert(!gate.takeReady(100, false));
    assert(!gate.takeReady(1099, false));
    assert(gate.takeReady(250, true));
    assert(!gate.pending());
    assert(!gate.takeReady(1100, true));
    // Missing/unsupported geometry has a bounded fallback, never a busy wait.
    gate.begin(2000, 1000);
    assert(!gate.takeReady(2999, false));
    assert(gate.takeReady(3000, false));
    assert(!gate.takeReady(3001, true));
    // Hide, rejection or close invalidates both a late lease and the timeout.
    gate.begin(4000, 1000);
    gate.cancel();
    assert(!gate.pending());
    assert(!gate.takeReady(4500, true));
    assert(!gate.takeReady(5000, false));
    // Updating contents must not extend the original first-show deadline.
    gate.begin(6000, 1000);
    gate.begin(6500, 1000);
    assert(gate.remaining(6500)==500);
    assert(gate.takeReady(7000, false));
    assert(gate.remaining(7000)==0);
    gate.begin(8000, 1000);
    gate.cancel();
    gate.begin(9000, 1000);
    assert(!gate.takeReady(9000, false));
    assert(gate.takeReady(9100, true));
}
