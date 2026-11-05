#pragma once

#include <QPointF>
#include <QString>
#include <functional>

class QWindow;

namespace LayerShellQt { class Window; }

namespace atok::detail {

class LayerShellSurface final {
public:
    enum class Backend { Offscreen, Xcb, Layer, QtToplevel, LayerUnavailable };
    struct Configuration {
        Backend backend=Backend::QtToplevel;
        bool protocolAdvertised=false;
        bool layerShellConfigured=false;
    };

    static Configuration configureBackend(const std::function<QWindow *()> &windowFactory,
                                          const QString &platform);
    static void applyInitialSettings(LayerShellQt::Window *window);
    static void applyPlacementSettings(LayerShellQt::Window *window, bool placed,
                                       const QPointF &local);
    static void applyPlacementSettings(QWindow *window, bool placed, const QPointF &local);
    static bool protocolAdvertised();
};

} // namespace atok::detail
