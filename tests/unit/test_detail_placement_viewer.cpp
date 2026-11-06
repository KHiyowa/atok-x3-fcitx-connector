// Offscreen contract for placement-only LayerShellQt updates. Local desktop
// conversion is covered by test_detail_placement_decision after extraction.
#include "../../src/detail/layer_shell_surface.h"
#include <QApplication>
#include <QWindow>
#include <LayerShellQt/Window>
#include <cassert>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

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
