// Placement dedup belongs to the surface, not to KWin or viewer content state.
#include "layer_shell_surface.h"
#include <QApplication>
#include <QWindow>
#include <LayerShellQt/Window>
#include <cassert>

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    QWindow window;
    auto *shell=LayerShellQt::Window::get(&window);
    assert(shell);
    atok::detail::LayerShellSurface::applyInitialSettings(shell);
    atok::detail::LayerShellSurface surface;
    int maps=0;
    QObject::connect(&window,&QWindow::visibleChanged,[&](bool visible){ if(visible) ++maps; });
    assert(!surface.adjacentApplied());
    assert(!surface.applyPlacement(nullptr,true,QPointF(218,21)));
    assert(!surface.adjacentApplied()); // no native handle means nothing was applied
    assert(!surface.applyPlacement(&window,false,QPointF(12,12)));
    assert(surface.applyPlacement(&window,true,QPointF(218,21)));
    assert(surface.adjacentApplied());
    assert(shell->margins()==QMargins(218,21,0,0));
    // A fresh KWin heartbeat may unlock first-show without changing margins.
    assert(!surface.applyPlacement(&window,true,QPointF(218,21)));
    assert(surface.adjacentApplied());
    assert(surface.applyPlacement(&window,true,QPointF(230,42)));
    assert(surface.applyPlacement(&window,false,QPointF(0,0)));
    assert(!surface.adjacentApplied());
    assert(shell->margins()==QMargins(0,12,12,0));
    assert(!surface.applyPlacement(&window,false,QPointF(999,999)));
    assert(!window.isVisible() && maps==0);
    assert(shell->keyboardInteractivity()==LayerShellQt::Window::KeyboardInteractivityNone);
    assert(!shell->activateOnShow() && shell->exclusionZone()==0);
}
