// The passive viewer must not flash to the fixed top-right position just
// because one KWin heartbeat reports no unambiguous input-method window.
// A real display boundary still falls back when no lease arrives.
#define main detail_visible_placement_program_main
#include "../../src/detail/viewer.cpp"
#undef main

#include <LayerShellQt/Window>
#include <cassert>

static QJsonObject display(int generation) {
    return {{"version",1},{"action","display"},{"token",QString::number(generation)},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",generation},{"ordinal",1},{"dictionaryId","homonym"}}},
        {"format","plain"},{"kind","用例"},{"heading",QString::number(generation)},
        {"dictionaries",QJsonArray{QJsonObject{{"id","homonym"},{"name","用例"},{"body","本文"}}}}};
}

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    Viewer viewer;
    struct State {
        bool placed=true;
        QPointF local{218,21};
    } state;
    viewer.testConfigureLayerPlacement([&state] {
        atok::detail::PlacementDecision decision;
        decision.placed=state.placed;
        decision.local=state.local;
        decision.reason=state.placed ? "lease" : "no-lease";
        return decision;
    });
    assert(viewer.message(display(1)));
    assert(viewer.isVisible());
    auto *shell=LayerShellQt::Window::get(viewer.windowHandle());
    assert(shell);

    // The first authenticated lease places the visible window beside the
    // candidate and records that placement on the layer surface.
    assert(viewer.testUpdatePlacement());
    assert(viewer.testAdjacentApplied());
    assert(shell->margins()==QMargins(218,21,0,0));
    assert(shell->anchors()==(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorLeft));

    // A transient lease loss (KWin sampled zero or two input-method windows
    // while the detail window is still legitimately visible) must not move
    // the already placed window to the fixed top-right corner.
    state.placed=false;
    assert(!viewer.testUpdatePlacement());
    assert(viewer.testAdjacentApplied());
    assert(shell->margins()==QMargins(218,21,0,0));
    assert(shell->anchors()==(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorLeft));

    // A later authenticated adjacent lease still moves the window.
    state.placed=true;
    state.local=QPointF(240,30);
    assert(viewer.testUpdatePlacement());
    assert(shell->margins()==QMargins(240,30,0,0));

    // Hidden is a real display boundary: the next map must use the fixed
    // fallback when no lease is available.
    viewer.hide();
    state.placed=false;
    assert(!viewer.testUpdatePlacement());
    assert(!viewer.testAdjacentApplied());
    assert(shell->margins()==QMargins(0,12,12,0));
    assert(shell->anchors()==(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorRight));
    return 0;
}
