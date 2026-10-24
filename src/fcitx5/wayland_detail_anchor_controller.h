#ifndef ATOK_FCITX_WAYLAND_DETAIL_ANCHOR_CONTROLLER_H
#define ATOK_FCITX_WAYLAND_DETAIL_ANCHOR_CONTROLLER_H

#include "detail_anchor_policy.h"
#include "wayland_detail_anchor.h"

#include <fcitx/event.h>
#include <fcitx/instance.h>
#include <fcitx/inputcontext.h>
#include <fcitx/focusgroup.h>
#include <fcitx-utils/handlertable.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <wayland-client.h>

namespace fcitx {
using WaylandConnectionCreated =
    std::function<void(const std::string &, wl_display *, FocusGroup *)>;
using WaylandConnectionClosed =
    std::function<void(const std::string &, wl_display *)>;
} // namespace fcitx

namespace atok {

struct DetailAnchorRequest {
    fcitx::InputContext *context = nullptr;
    fcitx::FocusGroup *focusGroup = nullptr;
    DetailAnchorState state;
};

class WaylandDetailAnchor {
public:
    using Getter = std::function<DetailAnchorRequest()>;
    WaylandDetailAnchor(fcitx::Instance *instance, Getter getter, bool diagnostics = false);
    ~WaylandDetailAnchor();
    WaylandDetailAnchor(const WaylandDetailAnchor &) = delete;
    WaylandDetailAnchor &operator=(const WaylandDetailAnchor &) = delete;

    void sync();
    void clear();

private:
    struct Connection;
    struct Lifetime;
    void scheduleSync();
    void syncNow();
    void flushUI(fcitx::Event &event);
    void cancelAndSync();
    void traceState(const DetailAnchorState &, const char *frontend, const char *ui,
                    uint32_t connections, bool eligible, bool mapped);
    Connection *eligibleConnection(const DetailAnchorRequest &, uint32_t &matches) const;
    fcitx::Instance *instance_;
    Getter getter_;
    std::vector<std::unique_ptr<Connection>> connections_;
    std::shared_ptr<Lifetime> lifetime_;
    fcitx::TrackableObjectReference<fcitx::InputContext> preparedContext_;
    fcitx::FocusGroup *preparedFocusGroup_ = nullptr;
    wl_display *preparedDisplay_ = nullptr;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> flushWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> focusWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> uiWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> destroyWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::WaylandConnectionCreated>> connectionCreated_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::WaylandConnectionClosed>> connectionClosed_;
    uint64_t scheduleGeneration_ = 0;
    bool queued_ = false;
    bool acquiring_ = false;
    bool diagnostics_ = false;
    std::string lastDiagnosticState_;
};

} // namespace atok

#endif
