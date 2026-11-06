#pragma once

#include "placement_bus.h"
#include "placement_script.h"
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace atok::detail {
struct PlacementScreen { QRectF workArea; QPointF origin; };
struct PlacementSnapshot { std::optional<QRectF> lease; std::optional<std::uint32_t> windowId; std::uint64_t acceptedRevision=0; };
struct PlacementDecision { bool placed=false; QPointF local{12,12}; std::uint32_t windowId=0; const char *reason="no-lease"; };
PlacementDecision decidePlacement(const PlacementSnapshot &, bool boundarySet, std::uint64_t boundaryRevision,
                                  const std::vector<PlacementScreen> &, const QSizeF &);

class KWinPlacementController final : public QObject {
public:
    using Handler=std::function<void()>;
    explicit KWinPlacementController(QString pane, QObject *parent=nullptr);
    KWinPlacementController(const QDBusConnection &, QString pane, QObject *parent=nullptr);
    ~KWinPlacementController() override;
    bool start(QString *error=nullptr, bool manageScript=true);
    void stop();
    bool started() const;
    std::uint64_t acceptedRevision() const;
    void setChangedHandler(Handler);
    void setAcceptedHandler(Handler);
    void beginFirstShowBoundary();
    void clearFirstShowBoundary();
    bool leaseAfterBoundary() const;
    PlacementDecision decision(const std::vector<PlacementScreen> &, const QSizeF &) const;
    PlacementDecision decision(const QSizeF &);
    bool placementReady(const QSizeF &) const;
    void setTraceContext(bool enabled, const char *backend);
    void clearTraceSample();
    void traceBusUnavailable(const QSizeF &);
private:
    PlacementSnapshot snapshot() const;
    void attachScreenSignals();
    QString pane_;
    std::unique_ptr<PlacementBus> bus_;
    std::unique_ptr<PlacementScript> script_;
    std::vector<QMetaObject::Connection> screenConnections_;
    Handler changed_,accepted_;
    std::uint64_t boundaryRevision_=0;
    bool boundarySet_=false;
    bool manageScript_=true;
    bool traceEnabled_=false;
    QString backend_;
    QString lastTrace_;
    void traceDecision(const PlacementDecision &, const PlacementSnapshot &, const std::vector<PlacementScreen> &, const QSizeF &);
};
}
