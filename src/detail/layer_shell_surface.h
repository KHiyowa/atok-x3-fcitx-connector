#pragma once

#include <QString>
#include <functional>
#include <QPointF>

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
    bool applyPlacement(QWindow *window, bool placed, const QPointF &local);
    bool adjacentApplied() const { return adjacentApplied_; }
private:
    bool adjacentApplied_=false;
    QPointF placementLocal_{12,12};
};

} // namespace atok::detail
