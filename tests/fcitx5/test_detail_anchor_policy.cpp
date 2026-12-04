#include "detail_anchor_policy.h"
#include <cstdlib>
#include <iostream>

static void check(bool value, const char *message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    atok::DetailAnchorState eligible{};
    eligible.placementEnabled=true;
    eligible.detailDisplayed=true;
    eligible.active=true;
    eligible.focused=true;
    eligible.snapshotValid=true;
    eligible.snapshotFocused=true;
    eligible.connectionMatches=true;
    eligible.panelEmpty=true;
    eligible.frontend="wayland";
    eligible.ui="classicui";
    check(atok::useDetailAnchor(eligible), "hidden native v1 detail needs anchor");
    auto explanation=eligible;
    explanation.detailDisplayed=false;
    explanation.explainDisplayed=true;
    check(atok::useDetailAnchor(explanation), "visible explanation also needs native anchor");
    explanation.panelEmpty=false;
    check(!atok::useDetailAnchor(explanation), "explanation must not override occupied panel");
    for (auto member : {&atok::DetailAnchorState::placementEnabled,
                        &atok::DetailAnchorState::detailDisplayed,
                        &atok::DetailAnchorState::active,
                        &atok::DetailAnchorState::focused,
                        &atok::DetailAnchorState::snapshotValid,
                        &atok::DetailAnchorState::snapshotFocused,
                        &atok::DetailAnchorState::connectionMatches,
                        &atok::DetailAnchorState::panelEmpty}) {
        auto state=eligible; state.*member=false;
        check(!atok::useDetailAnchor(state), "missing anchor precondition must fail closed");
    }
    for (auto member : {&atok::DetailAnchorState::snapshotVisible,
                        &atok::DetailAnchorState::clientSidePanel,
                        &atok::DetailAnchorState::customPanel}) {
        auto state=eligible; state.*member=true;
        check(!atok::useDetailAnchor(state), "visible or externally owned UI forbids anchor");
    }
    for (auto frontend : {"wayland_v2", "xim", "dbus", "ibus", "", "other"}) {
        auto state=eligible; state.frontend=frontend;
        check(!atok::useDetailAnchor(state), "other frontends must not acquire v1 panel");
    }
    auto kimpanel=eligible;
    kimpanel.ui="kimpanel";
    check(atok::useDetailAnchor(kimpanel), "hidden kimpanel detail needs anchor");
    kimpanel.panelEmpty=false;
    check(!atok::useDetailAnchor(kimpanel), "kimpanel must not override occupied panel");
    kimpanel=eligible; kimpanel.ui="kimpanel"; kimpanel.snapshotVisible=true;
    check(!atok::useDetailAnchor(kimpanel), "visible kimpanel candidates forbid anchor");
    kimpanel=eligible; kimpanel.ui="kimpanel"; kimpanel.clientSidePanel=true;
    check(!atok::useDetailAnchor(kimpanel), "client-owned kimpanel forbids anchor");
    for (auto ui : {"", "other"}) {
        auto state=eligible; state.ui=ui;
        check(!atok::useDetailAnchor(state), "unknown UI ownership is unsupported");
    }
    check(atok::isDetailAnchorUI("classicui"), "classicui must remain supported");
    check(atok::isDetailAnchorUI("kimpanel"), "kimpanel must share the anchor UI gate");
    for (auto ui : {"", "other", "ClassicUI", "kimpanel "}) {
        check(!atok::isDetailAnchorUI(ui), "unknown UI ownership must not pass the shared gate");
    }
}
