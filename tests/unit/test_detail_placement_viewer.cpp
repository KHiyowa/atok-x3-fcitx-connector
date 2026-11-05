// Offscreen contract for local margin conversion and the placement-only
// LayerShellQt update. It never maps a surface or connects to a compositor.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include "../../src/detail/layer_shell_surface.h"
#include <LayerShellQt/Window>
#include <cassert>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    // Negative logical output origin and a fractional candidate edge: the
    // output (screen geometry) origin is subtracted exactly once before layer
    // margins are set. The work-area origin may differ because of panels.
    const auto local=detailLocalPlacement(QRectF(-1150.5,50.5,80.25,100),
                                          QRectF(-1280,30,1280,690),
                                          QSizeF(560,420),QPointF(-1280,0));
    assert(local && *local==QPointF(218,51));
    // No side has room: keep the fixed placement rather than overlapping.
    assert(!detailLocalPlacement(QRectF(500,50,400,200),QRectF(0,0,1280,720),
                                 QSizeF(560,420),QPointF(0,0)));

    QWindow window;
    auto *shell=LayerShellQt::Window::get(&window);
    assert(shell);
    atok::detail::LayerShellSurface::applyInitialSettings(shell);
    // A placement-only update changes anchors and margins, and leaves the
    // passive layer/focus policy untouched.
    atok::detail::LayerShellSurface::applyPlacementSettings(shell,true,QPointF(218,21));
    assert(shell->anchors()==(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorLeft));
    assert(shell->margins()==QMargins(218,21,0,0));
    assert(shell->keyboardInteractivity()==LayerShellQt::Window::KeyboardInteractivityNone);
    assert(!shell->activateOnShow());
    assert(shell->layer()==LayerShellQt::Window::LayerTop);
    assert(shell->exclusionZone()==0);
    assert(shell->scope()==QStringLiteral("atok-detail-viewer"));
    assert(!window.isVisible());

    atok::detail::LayerShellSurface::applyPlacementSettings(shell,false,QPointF(0,0));
    assert(shell->anchors()==(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorRight));
    assert(shell->margins()==QMargins(0,12,12,0));
    assert(shell->keyboardInteractivity()==LayerShellQt::Window::KeyboardInteractivityNone);
    assert(!shell->activateOnShow());
    assert(shell->layer()==LayerShellQt::Window::LayerTop);
    assert(shell->exclusionZone()==0);
    assert(shell->scope()==QStringLiteral("atok-detail-viewer"));
    assert(!window.isVisible());

    // Updating placement must not silently reinitialize unrelated attributes.
    // A deliberately distinctive state makes redundant full setup observable.
    shell->setScope(QStringLiteral("placement-update-sentinel"));
    shell->setExclusiveZone(17);
    shell->setLayer(LayerShellQt::Window::LayerOverlay);
    atok::detail::LayerShellSurface::applyPlacementSettings(shell,true,QPointF(41,73));
    assert(shell->margins()==QMargins(41,73,0,0));
    assert(shell->scope()==QStringLiteral("placement-update-sentinel"));
    assert(shell->exclusionZone()==17);
    assert(shell->layer()==LayerShellQt::Window::LayerOverlay);
    atok::detail::LayerShellSurface::applyPlacementSettings(shell,false,QPointF(0,0));
    assert(shell->margins()==QMargins(0,12,12,0));
    assert(shell->scope()==QStringLiteral("placement-update-sentinel"));
    assert(shell->exclusionZone()==17);
    assert(shell->layer()==LayerShellQt::Window::LayerOverlay);
    assert(!window.isVisible());
    return 0;
}
