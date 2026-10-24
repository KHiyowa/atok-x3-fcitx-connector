#ifndef ATOK_FCITX_DETAIL_BRIDGE_H
#define ATOK_FCITX_DETAIL_BRIDGE_H
#include <fcitx-utils/event.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "protocol.h"

namespace atok {
// Optional, event-loop driven stdin bridge for the standalone detail viewer.
class DetailBridge {
public:
    explicit DetailBridge(fcitx::EventLoop &loop);
    ~DetailBridge();
    DetailBridge(const DetailBridge &) = delete;
    DetailBridge &operator=(const DetailBridge &) = delete;
    bool start(const std::string &executable);
    bool enabled() const;
    void display(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
                 uint32_t ordinal, const std::string &title, const std::string &body);
    void display(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
                 uint32_t ordinal, const std::string &title, const std::string &body,
                  const std::vector<DictionaryEntry> &dictionaries, bool includeHomonym=true);
    void display(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
                 uint32_t ordinal, const std::string &title, const std::string &body,
                 const std::vector<DictionaryEntry> &dictionaries, bool includeHomonym,
                 const std::vector<HomonymEntry> &homonyms);
    void hide(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration);
    void next(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
              uint32_t ordinal, const std::string &dictionaryId="homonym");
    void disable();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
#endif
