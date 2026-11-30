#include "layer_shell_surface.h"

#include <QMargins>
#include <QGuiApplication>
#include <QWindow>

#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
#include <LayerShellQt/Window>
#include <qguiapplication_platform.h>
#include <cstring>
#include <wayland-client.h>
#endif

#include <cmath>

namespace atok::detail {
namespace {

#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
struct LayerShellGlobalProbe { bool layerShell=false; };

void registryGlobal(void *data, wl_registry *, std::uint32_t, const char *interface,
                    std::uint32_t)
{
    if (std::strcmp(interface,"zwlr_layer_shell_v1")==0)
        static_cast<LayerShellGlobalProbe *>(data)->layerShell=true;
}

void registryGlobalRemove(void *, wl_registry *, std::uint32_t) {}

const wl_registry_listener registryListener={registryGlobal,registryGlobalRemove};
#endif

} // namespace

void LayerShellSurface::applyInitialSettings(LayerShellQt::Window *window)
{
#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
    if (!window) return;
    window->setLayer(LayerShellQt::Window::LayerTop);
    window->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    window->setActivateOnShow(false);
    window->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorRight);
    window->setMargins(QMargins(0,12,12,0));
    window->setExclusiveZone(0);
    window->setScope(QStringLiteral("atok-detail-viewer"));
#else
    (void)window;
#endif
}

void LayerShellSurface::applyPlacementSettings(LayerShellQt::Window *window, bool placed,
                                                const QPointF &local)
{
#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
    if (!window) return;
    if (!placed) {
        window->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
            | LayerShellQt::Window::AnchorRight);
        window->setMargins(QMargins(0,12,12,0));
        return;
    }
    window->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorLeft);
    window->setMargins(QMargins(static_cast<int>(std::lround(local.x())),
                                static_cast<int>(std::lround(local.y())),0,0));
#else
    (void)window;
    (void)placed;
    (void)local;
#endif
}

void LayerShellSurface::applyPlacementSettings(QWindow *window, bool placed, const QPointF &local)
{
#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
    if (!window) return;
    applyPlacementSettings(LayerShellQt::Window::get(window),placed,local);
#else
    (void)window;
    (void)placed;
    (void)local;
#endif
}

bool LayerShellSurface::protocolAdvertised()
{
#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
    auto *application=qApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!application || !application->display()) return false;
    auto *display=application->display();
    auto *registry=wl_display_get_registry(display);
    if (!registry) return false;
    LayerShellGlobalProbe probe;
    wl_registry_add_listener(registry,&registryListener,&probe);
    const bool ok=wl_display_roundtrip(display)>=0;
    wl_registry_destroy(registry);
    return ok && probe.layerShell;
#else
    return false;
#endif
}

bool LayerShellSurface::applyPlacement(QWindow *window, bool placed, const QPointF &local)
{
    if (!window) return false;
#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
    if (!LayerShellQt::Window::get(window)) return false;
#else
    return false;
#endif
    const QPointF effective=placed ? local : QPointF(12,12);
    if (adjacentApplied_==placed && (!placed || placementLocal_==effective)) return false;
    applyPlacementSettings(window,placed,effective);
    window->requestUpdate();
    adjacentApplied_=placed;
    placementLocal_=effective;
    return true;
}

LayerShellSurface::Configuration LayerShellSurface::configureBackend(
    const std::function<QWindow *()> &windowFactory, const QString &platform)
{
    Configuration result;
    if (platform==QStringLiteral("offscreen")) {
        result.backend=Backend::Offscreen;
    } else if (platform==QStringLiteral("xcb")) {
        result.backend=Backend::Xcb;
    } else if (platform==QStringLiteral("wayland")) {
#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
        result.protocolAdvertised=protocolAdvertised();
        if (!result.protocolAdvertised) {
            result.backend=Backend::LayerUnavailable;
        } else {
            auto *window=windowFactory ? windowFactory() : nullptr;
            if (window) {
                if (auto *shell=LayerShellQt::Window::get(window)) {
                    applyInitialSettings(shell);
                    result.layerShellConfigured=true;
                    result.backend=Backend::Layer;
                }
            }
            if (!result.layerShellConfigured) result.backend=Backend::LayerUnavailable;
        }
#else
        (void)windowFactory;
        result.backend=Backend::QtToplevel;
#endif
    }
    return result;
}

} // namespace atok::detail
