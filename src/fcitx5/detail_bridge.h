#ifndef ATOK_FCITX_DETAIL_BRIDGE_H
#define ATOK_FCITX_DETAIL_BRIDGE_H
#include <fcitx-utils/event.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "protocol.h"

namespace atok {
class DetailChildReaper {
public:
    explicit DetailChildReaper(fcitx::EventLoop &loop);
    ~DetailChildReaper();
    DetailChildReaper(const DetailChildReaper &) = delete;
    DetailChildReaper &operator=(const DetailChildReaper &) = delete;
    void shutdown();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend class DetailBridge;
};
// A user click on an internal electronic-dictionary A anchor, parsed from the
// viewer's framed JSON request on the same duplex socket that carries display
// frames. The word is the href target verbatim; a trailing U+3000 is data and
// is never trimmed.
struct DetailNavigationAction {
    std::string token;
    std::string requestToken;
    uint32_t session=0;
    uint64_t contextGeneration=0;
    uint64_t compositionGeneration=0;
    uint32_t ordinal=0;
    std::string dictionaryId; // source dictionary selected in the viewer
    std::string word;
    std::string pageToken;
    std::uint64_t revision=0;
};

struct DetailNavigationApplied {
    std::string token, requestToken, pageToken;
    std::uint32_t session=0, ordinal=0;
    std::uint64_t contextGeneration=0, compositionGeneration=0, revision=0;
    std::string dictionaryId, word;
};

struct DetailInsertAction {
    std::string token, requestToken;
    uint32_t session=0;
    uint64_t contextGeneration=0, compositionGeneration=0;
    uint32_t ordinal=0, activeTab=0;
    std::string dictionaryId, targetKind, text;
};

// The engine's answer to one navigation action. For a miss the resolved
// dictionary fields stay empty and only the miss flag is set.
struct DetailNavigationResult {
    std::string token;
    std::string requestToken;
    uint32_t session=0;
    uint64_t contextGeneration=0;
    uint64_t compositionGeneration=0;
    uint32_t ordinal=0;
    std::string dictionaryId; // original source identity, echoed verbatim
    std::string word;         // echoed target, verbatim
    std::string pageToken;
    std::uint64_t revision=0;
    bool miss=false;
    // An engine-side rejection (worker error, stale identity at completion) is
    // not a miss: the viewer clears its pending action and keeps prior content.
    bool cancel=false;
    std::string id,name,body; // resolved dictionary (format is always atok)
    std::vector<DictionaryResource> resources;
};

// Optional, event-loop driven stdin bridge for the standalone detail viewer.
class DetailBridge {
public:
    using NavigationHandler = std::function<void(const DetailNavigationAction &)>;
    using NavigationAppliedHandler = std::function<void(const DetailNavigationApplied &)>;
    using InsertHandler = std::function<void(const DetailInsertAction &)>;
    explicit DetailBridge(fcitx::EventLoop &loop, DetailChildReaper *reaper=nullptr);
    ~DetailBridge();
    DetailBridge(const DetailBridge &) = delete;
    DetailBridge &operator=(const DetailBridge &) = delete;
    bool start(const std::string &executable, const std::string &pane={});
    bool enabled() const;
    bool recoverableFailure() const;
    // Install the handler that receives validated viewer navigation actions.
    // It runs on the Fcitx event-loop thread and must not block.
    void setNavigationHandler(NavigationHandler handler);
    // Separate receipt for a visible page actually applied by the viewer.
    void setNavigationAppliedHandler(NavigationAppliedHandler handler);
    void setInsertHandler(InsertHandler handler);
    void setInsertCapability(bool candidates,bool spans);
    // Send the result of the outstanding traversal back to the viewer. Writes
    // only to the private helper socket, never to the process stdout.
    bool navigationResult(const DetailNavigationResult &result);
    void display(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
                 uint32_t ordinal, const std::string &title, const std::string &body);
    void display(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
                 uint32_t ordinal, const std::string &title, const std::string &body,
                  const std::vector<DictionaryEntry> &dictionaries, bool includeHomonym=true);
    void display(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
                 uint32_t ordinal, const std::string &title, const std::string &body,
                  const std::vector<DictionaryEntry> &dictionaries, bool includeHomonym,
                  const std::vector<HomonymEntry> &homonyms, bool currentSpan=false,
                  const std::string &preferredDictionaryId={}, bool forceSelectIdentity=false);
    void hide(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration, bool currentSpan=false);
    // Proofreading explanation is an independent scope in the same helper
    // process, with dictionaryId/targetKind "explain" and ordinal 0.
    void explainDisplay(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
                        const std::string &heading, const std::vector<ExplainLine> &lines);
    void explainHide(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration);
    void stopAudio(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
                   uint32_t ordinal, const std::string &dictionaryId, bool currentSpan=false);
    void next(uint32_t session, uint64_t contextGeneration, uint64_t compositionGeneration,
              uint32_t ordinal, const std::string &dictionaryId="homonym", bool currentSpan=false);
    // Notification-driven tab selection. Both frames are control messages:
    // they never advance the snapshot identity and never stop audio.
    void selectExplain(uint32_t session, uint64_t contextGeneration,
                       uint64_t compositionGeneration);
    void selectDetail(uint32_t session, uint64_t contextGeneration,
                      uint64_t compositionGeneration, uint32_t ordinal,
                      const std::string &dictionaryId, bool currentSpan,
                      uint32_t family, const std::string &targetDictionaryId);
    void disable();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
bool validInsertText(const std::string &text,std::size_t *units=nullptr,std::size_t *bytes=nullptr);
}
#endif
