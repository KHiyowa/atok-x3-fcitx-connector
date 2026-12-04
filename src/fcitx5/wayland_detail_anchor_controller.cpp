#include "wayland_detail_anchor_controller.h"

#include <fcitx/addoninstance.h>
#include <fcitx/addonmanager.h>
#include <fcitx-utils/capabilityflags.h>
#include <fcitx/event.h>
#include <fcitx/inputpanel.h>
#include <fcitx/userinterfacemanager.h>
#include <fcitx-utils/eventdispatcher.h>

#include <algorithm>
#include <cstdio>
#include <time.h>
#include <utility>

FCITX_ADDON_DECLARE_FUNCTION(
    WaylandModule, addConnectionCreatedCallback,
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::WaylandConnectionCreated>>(
        fcitx::WaylandConnectionCreated));
FCITX_ADDON_DECLARE_FUNCTION(
    WaylandModule, addConnectionClosedCallback,
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::WaylandConnectionClosed>>(
        fcitx::WaylandConnectionClosed));

namespace atok {
struct WaylandDetailAnchor::Connection {
    std::string name;
    wl_display *display = nullptr; // borrowed from the Wayland addon
    fcitx::FocusGroup *focusGroup = nullptr;
    DetailAnchorConnection anchor;

    Connection(std::string connectionName, wl_display *borrowed,
               fcitx::FocusGroup *group)
        : name(std::move(connectionName)), display(borrowed), focusGroup(group),
          anchor(borrowed) {}
};

struct WaylandDetailAnchor::Lifetime {
    WaylandDetailAnchor *owner = nullptr;
};

WaylandDetailAnchor::WaylandDetailAnchor(fcitx::Instance *instance, Getter getter, bool diagnostics)
    : instance_(instance), getter_(std::move(getter)),
      lifetime_(std::make_shared<Lifetime>()), diagnostics_(diagnostics) {
    lifetime_->owner = this;
    const auto weak = std::weak_ptr<Lifetime>(lifetime_);

    flushWatcher_ = instance_->watchEvent(
        fcitx::EventType::InputContextFlushUI, fcitx::EventWatcherPhase::PreInputMethod,
        [weak](fcitx::Event &event) {
            if (auto life = weak.lock(); life && life->owner) life->owner->flushUI(event);
        });
    focusWatcher_ = instance_->watchEvent(
        fcitx::EventType::FocusGroupFocusChanged, fcitx::EventWatcherPhase::PreInputMethod,
        [weak](fcitx::Event &) {
            if (auto life = weak.lock(); life && life->owner) life->owner->cancelAndSync();
        });
    uiWatcher_ = instance_->watchEvent(
        fcitx::EventType::UIChanged, fcitx::EventWatcherPhase::PreInputMethod,
        [weak](fcitx::Event &) {
            if (auto life = weak.lock(); life && life->owner) life->owner->cancelAndSync();
        });
    destroyWatcher_ = instance_->watchEvent(
        fcitx::EventType::InputContextDestroyed, fcitx::EventWatcherPhase::PreInputMethod,
        [weak](fcitx::Event &) {
            if (auto life = weak.lock(); life && life->owner) life->owner->cancelAndSync();
        });

    // The module may be absent or disabled. Placement is optional and must
    // never affect ordinary input when its public addon API is unavailable.
    auto *wayland = instance_->addonManager().lookupAddon("wayland");
    if (!wayland) return;
    connectionCreated_ = wayland->call<fcitx::IWaylandModule::addConnectionCreatedCallback>(
        [weak](const std::string &name, wl_display *display, fcitx::FocusGroup *group) {
            auto life = weak.lock();
            if (!life || !life->owner || !display) return;
            auto *self = life->owner;
            self->clear();
            self->connections_.erase(
                std::remove_if(self->connections_.begin(), self->connections_.end(),
                               [display](const auto &item) { return item->display == display; }),
                self->connections_.end());
            self->connections_.push_back(std::make_unique<Connection>(name, display, group));
            self->scheduleSync();
        });
    connectionClosed_ = wayland->call<fcitx::IWaylandModule::addConnectionClosedCallback>(
        [weak](const std::string &name, wl_display *display) {
            auto life = weak.lock();
            if (!life || !life->owner) return;
            auto *self = life->owner;
            self->clear();
            self->connections_.erase(
                std::remove_if(self->connections_.begin(), self->connections_.end(),
                               [display, &name](const auto &item) {
                                   return item->display == display && item->name == name;
                               }),
                self->connections_.end());
            self->scheduleSync();
        });
}

WaylandDetailAnchor::~WaylandDetailAnchor() {
    clear();
    if (lifetime_) lifetime_->owner = nullptr;
    connectionCreated_.reset();
    connectionClosed_.reset();
    flushWatcher_.reset();
    focusWatcher_.reset();
    uiWatcher_.reset();
    destroyWatcher_.reset();
    connections_.clear();
    lifetime_.reset();
}

void WaylandDetailAnchor::sync() { scheduleSync(); }

void WaylandDetailAnchor::scheduleSync() {
    if (queued_) return;
    queued_ = true;
    const uint64_t generation = scheduleGeneration_;
    const auto weak = std::weak_ptr<Lifetime>(lifetime_);
    instance_->eventDispatcher().schedule([weak, generation]() {
        if (auto life = weak.lock(); life && life->owner) {
            auto *self = life->owner;
            if (self->scheduleGeneration_ != generation) return;
            self->queued_ = false;
            self->syncNow();
        }
    });
}

void WaylandDetailAnchor::clear() {
    ++scheduleGeneration_;
    queued_ = false;
    preparedContext_.unwatch();
    preparedFocusGroup_ = nullptr;
    preparedDisplay_ = nullptr;
    for (auto &connection : connections_) connection->anchor.setWanted(false);
}

void WaylandDetailAnchor::cancelAndSync() {
    clear();
    scheduleSync();
}

void WaylandDetailAnchor::flushUI(fcitx::Event &event) {
    auto *flush = dynamic_cast<fcitx::InputContextFlushUIEvent *>(&event);
    if (!flush || flush->component() != fcitx::UserInterfaceComponent::InputPanel) return;
    const auto request = getter_ ? getter_() : DetailAnchorRequest{};
    const bool sameEmptyOwner = request.context == flush->inputContext() && request.context &&
        request.state.panelEmpty && !request.state.clientSidePanel && !request.state.customPanel &&
        isDetailAnchorUI(request.state.ui);
    if (!sameEmptyOwner) clear();
    // flush() is observed before UIManager's UI dispatch. Reevaluate
    // only after that dispatch has had a chance to update the real panel. A
    // controller-requested synchronous flush is already followed by a fresh
    // getter in syncNow(), so it must not enqueue another acquisition pass.
    if (!acquiring_) scheduleSync();
}

WaylandDetailAnchor::Connection *
WaylandDetailAnchor::eligibleConnection(const DetailAnchorRequest &request,
                                        uint32_t &matches) const {
    matches = 0;
    if (!request.context || !request.focusGroup || !request.context->hasFocus()) return nullptr;
    const size_t rawMatches = static_cast<size_t>(std::count_if(
        connections_.begin(), connections_.end(), [&request](const auto &connection) {
            return connection->focusGroup == request.focusGroup;
        }));
    matches = static_cast<uint32_t>(std::min<size_t>(rawMatches, 32));
    if (rawMatches != 1) return nullptr;
    for (const auto &connection : connections_) {
        if (connection->focusGroup != request.focusGroup) continue;
        auto state = request.state;
        state.connectionMatches = true;
        return useDetailAnchor(state) ? connection.get() : nullptr;
    }
    return nullptr;
}

void WaylandDetailAnchor::syncNow() {
    auto request = getter_ ? getter_() : DetailAnchorRequest{};
    uint32_t matches = 0;
    Connection *target = eligibleConnection(request, matches);
    auto diagnostic = [this](const DetailAnchorRequest &sample, uint32_t count,
                              bool allowed, bool mapped) {
        if (!diagnostics_) return;
        if (!sample.context) {
            traceState(sample.state, "unknown", "unknown", count, allowed, mapped);
            return;
        }
        std::string frontendName(sample.context->frontendName());
        const char *frontend = frontendName == "wayland" ? "wayland" :
            frontendName == "wayland_v2" ? "wayland_v2" : frontendName == "dbus" ? "dbus" :
            frontendName == "xim" ? "xim" : frontendName == "ibus" ? "ibus" : "other";
        const std::string currentUI = instance_->userInterfaceManager().currentUI();
        const char *ui = currentUI == "classicui" ? "classicui" : currentUI == "kimpanel" ? "kimpanel" :
            currentUI.empty() ? "unknown" : "other";
        traceState(sample.state, frontend, ui, count, allowed, mapped);
    };
    if (!target) {
        clear();
        diagnostic(request, matches, false, false);
        return;
    }

    const bool alreadyPrepared = preparedContext_.get() == request.context &&
        preparedFocusGroup_ == request.focusGroup && preparedDisplay_ == target->display;
    if (!alreadyPrepared) {
        // Remove any previous owner's panel before asking the current UI to
        // flush its current (possibly still-visible) input panel synchronously.
        auto *const acquiringContext = request.context;
        auto *const acquiringGroup = request.focusGroup;
        clear();
        const uint64_t acquisitionGeneration = scheduleGeneration_;
        {
            struct AcquiringGuard {
                bool &value;
                explicit AcquiringGuard(bool &flag) : value(flag) { value = true; }
                ~AcquiringGuard() { value = false; }
            } guard(acquiring_);
            acquiringContext->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel, true);
        }
        if (acquisitionGeneration != scheduleGeneration_) return;

        // The synchronous UI dispatch may have changed focus, UI ownership,
        // candidate contents, or connection uniqueness. Never use the state
        // sampled before that dispatch to create the input-panel surface.
        request = getter_ ? getter_() : DetailAnchorRequest{};
        target = eligibleConnection(request, matches);
        if (!target || request.context != acquiringContext || request.focusGroup != acquiringGroup) {
            clear();
            diagnostic(request, matches, false, false);
            return;
        }
        preparedContext_ = request.context->watch();
        preparedFocusGroup_ = request.focusGroup;
        preparedDisplay_ = target->display;
    }
    for (auto &connection : connections_)
        connection->anchor.setWanted(connection.get() == target);
    diagnostic(request, matches, true, target->anchor.mapped());
}

void WaylandDetailAnchor::traceState(const DetailAnchorState &state, const char *frontend,
                                     const char *ui, uint32_t connections, bool eligible,
                                     bool mapped) {
    if (!diagnostics_) return;
    const int panelEmpty = state.panelEmpty ? 1 : 0;
    char signature[256];
    const int n = std::snprintf(signature, sizeof(signature),
        "frontend=%s ui=%s eligible=%d connections=%u mapped=%d panel_empty=%d",
        frontend, ui, eligible ? 1 : 0, connections, mapped ? 1 : 0, panelEmpty);
    if (n < 0 || static_cast<size_t>(n) >= sizeof(signature) || lastDiagnosticState_ == signature) return;
    lastDiagnosticState_ = signature;
    timespec now{};
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return;
    const uint64_t timeUs = static_cast<uint64_t>(now.tv_sec) * 1000000ULL +
        static_cast<uint64_t>(now.tv_nsec / 1000);
    std::fprintf(stderr,
        "ATOK detail component=anchor event=state %s time_us=%llu\n", signature,
        static_cast<unsigned long long>(timeUs));
}

} // namespace atok
