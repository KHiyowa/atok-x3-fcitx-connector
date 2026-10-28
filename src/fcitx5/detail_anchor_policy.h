#ifndef ATOK_DETAIL_ANCHOR_POLICY_H
#define ATOK_DETAIL_ANCHOR_POLICY_H

#include <string>

namespace atok {

// A deliberately fail-closed description of the state needed before a
// native Wayland input-panel surface may be used as a detail-window anchor.
struct DetailAnchorState {
    bool placementEnabled = false;
    bool detailDisplayed = false;
    bool explainDisplayed = false;
    bool active = false;
    bool focused = false;
    bool snapshotValid = false;
    bool snapshotFocused = false;
    bool snapshotVisible = false;
    bool connectionMatches = false;
    bool panelEmpty = false;
    bool clientSidePanel = false;
    bool customPanel = false;
    std::string frontend;
    std::string ui;
};

inline bool useDetailAnchor(const DetailAnchorState &state) {
    return state.placementEnabled && (state.detailDisplayed || state.explainDisplayed) && state.active &&
           state.focused && state.snapshotValid && state.snapshotFocused &&
           !state.snapshotVisible && state.connectionMatches && state.panelEmpty &&
           !state.clientSidePanel && !state.customPanel &&
           state.frontend == "wayland" && state.ui == "classicui";
}

} // namespace atok

#endif
