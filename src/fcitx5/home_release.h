#ifndef ATOK_FCITX_HOME_RELEASE_H
#define ATOK_FCITX_HOME_RELEASE_H

#include <cstdint>

class HomeReleaseGuard {
public:
    void capture(uint32_t code) {
        pending_ = true;
        code_ = code;
        repeatConsumed_ = false;
    }

    void reset() {
        pending_ = false;
        code_ = 0;
        repeatConsumed_ = false;
    }

    bool consume(uint32_t code, bool isRelease, bool isRepeat) {
        if (!pending_) {
            return false;
        }
        // A new non-repeat press means the original release was lost. Let that
        // press through normally, but discard the stale suppression first.
        if (!isRelease && !isRepeat) {
            reset();
            return false;
        }
        if (code_ && code && code != code_) {
            return false;
        }
        if (isRelease) {
            reset();
            return true;
        }
        if (isRepeat) {
            repeatConsumed_ = true;
            return true;
        }
        return false;
    }

private:
    uint32_t code_ = 0;
    bool pending_ = false;
    bool repeatConsumed_ = false;
};

#endif
