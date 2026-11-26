#include "../../src/fcitx5/insert_nonce.h"
#include <cassert>
#include <string>

int main() {
    InsertNonceTracker tracker;
    for (unsigned display=1;display<=300;++display) {
        const auto token=std::to_string(display);
        const auto request=token+"-insert-"+std::to_string(display);
        assert(tracker.consume(token,request));
        assert(!tracker.consume(token,request));
    }
    assert(!tracker.consume("300","299-insert-301"));
    assert(!tracker.consume("300","300-insert-0"));
    assert(!tracker.consume("300","300-insert-299"));
    assert(tracker.consume("300","300-insert-301"));
    assert(!tracker.consume("300","300-insert-18446744073709551616"));
    for (unsigned serial=302;serial<=600;++serial) {
        const auto request="300-insert-"+std::to_string(serial);
        assert(tracker.consume("300",request));
        assert(!tracker.consume("300",request));
    }
}
