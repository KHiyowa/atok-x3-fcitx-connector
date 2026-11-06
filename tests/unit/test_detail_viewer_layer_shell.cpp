// Configuration contract for the experimental native-Wayland layer surface.
// This runs under the offscreen QPA: it only inspects the settings applied to
// the LayerShellQt window object and never creates a compositor surface.
#include "../../src/detail/layer_shell_surface.h"
#include <QApplication>
#include <QWindow>
#include <LayerShellQt/Window>
#include <cassert>

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    QWindow window;
    auto *shell=LayerShellQt::Window::get(&window);
    assert(shell);
    atok::detail::LayerShellSurface::applyInitialSettings(shell);
    assert(shell->layer()==LayerShellQt::Window::LayerTop);
    assert(shell->keyboardInteractivity()==LayerShellQt::Window::KeyboardInteractivityNone);
    assert(!shell->activateOnShow());
    assert(shell->anchors()==(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorRight));
    assert(shell->margins()==QMargins(0,12,12,0));
    assert(shell->exclusionZone()==0);
    assert(shell->scope()==QStringLiteral("atok-detail-viewer"));
    // Under a non-Wayland QPA there is no public Wayland application object, so
    // the fail-closed capability check must report absence.
    assert(!atok::detail::LayerShellSurface::protocolAdvertised());
    // Detect capability before creating any native window. In particular a
    // missing layer-shell global must not silently create an xdg-toplevel.
    int requestedWindows=0;
    const auto unavailable=atok::detail::LayerShellSurface::configureBackend(
        [&]() -> QWindow * { ++requestedWindows; return &window; },
        QStringLiteral("wayland"));
    assert(requestedWindows==0);
    assert(unavailable.backend==atok::detail::LayerShellSurface::Backend::LayerUnavailable);
    assert(!unavailable.protocolAdvertised && !unavailable.layerShellConfigured);
    return 0;
}
