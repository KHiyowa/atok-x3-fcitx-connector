#ifndef ATOK_FCITX_INSERT_NONCE_H
#define ATOK_FCITX_INSERT_NONCE_H

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

class InsertNonceTracker {
public:
    bool consume(std::string_view display, std::string_view request) {
        constexpr std::string_view marker = "-insert-";
        const auto prefix = display.size();
        if (request.size() <= prefix + marker.size() ||
            request.substr(0, prefix) != display ||
            request.substr(prefix, marker.size()) != marker) {
            return false;
        }
        const auto digits = request.substr(prefix + marker.size());
        uint64_t serial = 0;
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), serial);
        if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() ||
            serial == 0 || serial > MaxSerial) {
            return false;
        }
        if (display != display_) {
            display_.assign(display);
            highWater_ = 0;
        }
        if (serial <= highWater_) return false;
        highWater_ = serial;
        return true;
    }

private:
    static constexpr uint64_t MaxSerial = 9007199254740991ULL;
    std::string display_;
    uint64_t highWater_=0;
};

#endif
