// Geometry receiver for the experimental adjacent placement and its managed KWin script.
//
// The service accepts one method, UpdateGeometry(QString), and only from the
// process that currently owns org.kde.KWin with the viewer's effective UID.
// Content, display, hide and focus operations are intentionally not part of
// this interface; those stay on the existing stdin protocol.
#pragma once

#include "placement_policy.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QElapsedTimer>
#include <QObject>
#include <QRectF>
#include <QString>
#include <cstdint>
#include <functional>
#include <optional>

class QDBusServiceWatcher;
class QTimer;

namespace atok::detail {

class PlacementBus final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.atokx3.DetailPlacement")
public:
    using ChangeHandler = std::function<void()>;

    explicit PlacementBus(QObject *parent=nullptr);
    explicit PlacementBus(QString pane, QObject *parent=nullptr);
    // The explicit connection is for private-bus tests and does not bypass any
    // authentication: the same owner/UID checks are always applied.
    explicit PlacementBus(const QDBusConnection &connection, QObject *parent=nullptr);
    PlacementBus(const QDBusConnection &connection, QString pane, QObject *parent=nullptr);
    ~PlacementBus() override;

    bool start(QString *error=nullptr);
    void stop();
    void setChangeHandler(ChangeHandler handler);
    // Separate from deduplicated changes: fires once for each authenticated,
    // valid active lease acceptance, including an unchanged-geometry heartbeat.
    void setAcceptedHandler(ChangeHandler handler);
    // Monotonic accepted-update revision; unauthenticated, malformed, and
    // inactive updates do not advance it. Used to fence first-show placement.
    std::uint64_t acceptedRevision() const { return acceptedRevision_; }

    // Freshness is evaluated against the receiver's monotonic clock.
    std::optional<QRectF> current() const;
    // Anonymous per-script-run correlation id, valid under the same freshness
    // rules as current(). std::nullopt for an absent, expired or malformed
    // lease; it is never a KWin internal window id.
    std::optional<std::uint32_t> currentWindowId() const;
    bool started() const { return started_; }

public slots:
    // The only method exported on org.atokx3.DetailPlacement. Content and
    // lifetime operations deliberately stay on the private stdin protocol.
    Q_SCRIPTABLE void UpdateGeometry(const QString &payload);

private slots:
    void poll();

private:
    bool trustedCaller() const;
    QString queryNameOwner(const QString &name) const;
    bool querySenderUid(const QString &uniqueName, unsigned int &uid) const;
    void onKwinOwnerChanged(const QString &newOwner);
    void notifyIfChanged();

    QDBusConnection bus_;
    QString serviceName_;
    QString objectPath_;
    QDBusServiceWatcher *watcher_=nullptr;
    QTimer *timer_=nullptr;
    GeometryLease lease_;
    QElapsedTimer clock_;
    ChangeHandler handler_;
    ChangeHandler acceptedHandler_;
    std::uint64_t acceptedRevision_=0;
    QString kwinOwner_;
    bool serviceRegistered_=false;
    bool objectRegistered_=false;
    bool started_=false;
    bool hasNotified_=false;
    QRectF notified_;
    std::uint32_t notifiedId_=0;
};

} // namespace atok::detail
