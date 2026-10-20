// Configuration contract for the experimental native-Wayland layer surface.
// This runs under the offscreen QPA: it only inspects the settings applied to
// the LayerShellQt window object and never creates a compositor surface.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <LayerShellQt/Window>
#include <cassert>

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    QWindow window;
    auto *shell=LayerShellQt::Window::get(&window);
    assert(shell);
    applyDetailLayerShellSettings(shell);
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
    assert(!layerShellProtocolAdvertised());
    return 0;
}
