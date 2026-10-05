#include "engine.h"
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
class AtokFactory : public fcitx::AddonFactory {
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new atok::Engine(manager->instance());
    }
};
FCITX_ADDON_FACTORY(AtokFactory)
