// Test-only Fcitx5 addon used by the installed GTK2 acceptance probe.
//
// Its single job is to activate the *product* Fcitx action registered as
// "atokx3-propertyaux" through the public Fcitx API
// (fcitx::UserInterfaceManager::lookupAction() plus fcitx::Action::activate()
// with the actual current input context), exactly like a user choosing the
// entry from the input-method status menu.  This is deliberately kept out of
// the product: no product header or binary is copied anywhere, and the addon
// lives only in the probe scratch tree.
//
// The activation is gated on an external trigger file so the runner controls
// the exact moment (the ordinary input session must already be idle).  The
// addon records whether the action existed and whether the activation call was
// issued so the acceptance can prove the trigger was genuine and not merely an
// argv match on the CLI.
#include <fcitx/action.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addoninstance.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/instance.h>
#include <fcitx/userinterfacemanager.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/eventloopinterface.h>
#include <fcitx-utils/log.h>

#include <cstdint>
#include <ctime>
#include <fstream>
#include <string>

#include <unistd.h>

namespace {

constexpr const char *kTrigger = "/evidence/private/menu-trigger";
constexpr const char *kRecord = "/evidence/private/menu-action.log";

uint64_t monotonicUsec() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000ULL +
           static_cast<uint64_t>(ts.tv_nsec) / 1000ULL;
}

class MenuProbeAddon : public fcitx::AddonInstance {
public:
    explicit MenuProbeAddon(fcitx::AddonManager *manager) : instance_(manager->instance()) {
        timer_ = instance_->eventLoop().addTimeEvent(
            CLOCK_MONOTONIC, monotonicUsec() + 200000, 100000,
            [this](fcitx::EventSourceTime *timer, uint64_t) { return poll(timer); });
    }

private:
    void record(const std::string &line) {
        std::ofstream file(kRecord, std::ios::app);
        if (file) {
            file << line << '\n';
        }
        FCITX_INFO() << "ATOK menu probe " << line;
    }

    int readGeneration() const {
        std::ifstream file(kTrigger);
        int generation = 0;
        if (!(file >> generation)) {
            return 0;
        }
        return generation;
    }

    bool poll(fcitx::EventSourceTime *timer) {
        timer->setNextInterval(200000);
        timer->setOneShot();
        const int generation = readGeneration();
        if (generation <= activated_) {
            return true;
        }
        fcitx::Action *action =
            instance_->userInterfaceManager().lookupAction("atokx3-propertyaux");
        if (!action) {
            record("action_exists=false");
            return true;
        }
        fcitx::InputContext *ic = instance_->mostRecentInputContext();
        if (!ic) {
            record("context_ready=false");
            return true;
        }
        // One activation per trigger generation so the runner can re-arm the
        // action only when the engine refused a busy/nonexistent session, and
        // so a successful launch is never followed by a duplicate.
        activated_ = generation;
        record("action_exists=true");
        action->activate(ic);
        record("activate_complete=true");
        return true;
    }

    fcitx::Instance *instance_;
    std::unique_ptr<fcitx::EventSourceTime> timer_;
    int activated_ = 0;
};

class MenuProbeFactory : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new MenuProbeAddon(manager);
    }
};

}  // namespace

FCITX_ADDON_FACTORY(MenuProbeFactory)
