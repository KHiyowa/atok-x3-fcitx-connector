#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace atok::detail {

enum class LinkKind { External, Dictionary };
struct Link { LinkKind kind; std::string target; };
struct RenderResult { std::string html; std::vector<Link> links; bool unsupported = false; };
RenderResult renderMarkup(const std::string &markup);

struct Identity {
    std::uint32_t session;
    std::uint64_t contextGeneration;
    std::uint64_t compositionGeneration;
    std::uint32_t ordinal;
    std::string dictionaryId;
    bool operator==(const Identity &) const = default;
};
struct Ticket { Identity identity; std::uint64_t token; };

class Controller {
public:
    void observe(const Identity &identity, bool eligible, bool automatic, std::uint64_t nowMs);
    void input(std::uint64_t nowMs);
    std::optional<Ticket> due(std::uint64_t nowMs);
    std::optional<Ticket> manual();
    bool accept(const Ticket &ticket);
    void invalidate();
private:
    std::optional<Identity> identity_;
    bool eligible_ = false;
    bool automatic_ = false;
    bool inFlight_ = false;
    bool issued_ = false;
    std::uint64_t since_ = 0;
    std::uint64_t token_ = 0;
    std::optional<Ticket> outstanding_;
};

}
