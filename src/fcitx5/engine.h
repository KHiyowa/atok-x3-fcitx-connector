#ifndef ATOK_FCITX_ENGINE_H
#define ATOK_FCITX_ENGINE_H
#include "async_client.h"
#include "settings_broker.h"
#include "kana_layout.h"
#include "connector_config.h"
#include <fcitx/inputmethodengine.h>
#include <fcitx/inputcontext.h>
#include <fcitx/instance.h>
#include <fcitx/action.h>

namespace atok {
class Engine : public fcitx::InputMethodEngine {
public:
    explicit Engine(fcitx::Instance *instance);
    ~Engine() override;
    void activate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void deactivate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void reset(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void keyEvent(const fcitx::InputMethodEntry &, fcitx::KeyEvent &) override;
    bool busy() const { return client_.busy(); }
    const fcitx::Configuration *getConfig() const override { return &config_; }
    void setConfig(const fcitx::RawConfig &) override;
    void reloadConfig() override;
private:
    struct PendingKey {
        fcitx::Key raw;
        int time;
        std::array<uint32_t, 3> wire;
        bool forwarded=false;
    };
    void reply(const Request &, const Reply &);
    void failure(const std::string &);
    void clearPanel();
    void destroyContext(fcitx::InputContext *);
    void showCandidates(const SnapshotData &);
    void lookup(uint64_t generation, uint32_t action, uint32_t ordinal);
    void traceLifecycle(const char *, fcitx::InputContext *, fcitx::EventType);
    struct DeferredKey { fcitx::Key raw; bool release; int time; uint64_t epoch; };
    bool submitKey(const DeferredKey &);
    void openSettings();
    fcitx::Instance *instance_;
    AsyncClient client_;
    std::unique_ptr<SettingsBroker> settingsBroker_;
    std::unique_ptr<fcitx::SimpleAction> settingsAction_;
    std::string settingsSocket_, settingsLauncher_, settingsSchema_, settingsPython_;
    bool settingsPending_=false;
    bool settingsComposition_=false;
    ConnectorConfig config_;
    std::unique_ptr<KanaLayout> kanaLayout_=std::make_unique<KanaLayout>();
    bool layoutConfigValid_=true;
    bool kanaMode_=false, settingsInitializing_=false;
    std::optional<bool> pendingKanaMode_;
    fcitx::TrackableObjectReference<fcitx::InputContext> context_;
    uint32_t session_=0, nextSession_=1;
    bool active_=false, created_=false, failed_=false;
    bool inlinePreedit_=false;
    bool traceLifecycle_=false;
    bool resetChecking_=false, resetEmpty_=false;
    bool resetCancel_=false, resetSawState_=false;
    uint64_t epoch_=1;
    std::deque<DeferredKey> deferredKeys_;
    bool candidatesVisible_=false;
    uint64_t candidateGeneration_=0;
    std::shared_ptr<int> candidateLifetime_=std::make_shared<int>(0);
    std::deque<PendingKey> keys_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> destroyWatcher_;
    std::unique_ptr<fcitx::EventSourceTime> heartbeat_;
};
} // namespace atok
#endif
