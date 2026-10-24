#pragma once

#include <cstdint>

namespace atok::detail {

class FirstShowGate {
public:
    void begin(std::uint64_t nowMs, std::uint64_t timeoutMs) {
        if (pending_) return;
        pending_=true;
        deadline_=nowMs + timeoutMs;
    }
    bool pending() const { return pending_; }
    std::uint64_t remaining(std::uint64_t nowMs) const {
        return !pending_ || nowMs >= deadline_ ? 0 : deadline_ - nowMs;
    }
    bool takeReady(std::uint64_t nowMs, bool placed) {
        if (!pending_) return false;
        if (!placed && nowMs < deadline_) return false;
        pending_=false;
        return true;
    }
    void cancel() { pending_=false; }
private:
    bool pending_=false;
    std::uint64_t deadline_=0;
};

} // namespace atok::detail
