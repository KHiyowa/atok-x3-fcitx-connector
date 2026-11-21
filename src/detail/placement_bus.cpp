#include "placement_bus.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <unistd.h>

namespace atok::detail {

namespace {
constexpr auto kService="org.atokx3.DetailPlacement";
constexpr auto kPath="/Placement";
constexpr int kPollMs=200;
constexpr int kBusTimeoutMs=500;
} // namespace

PlacementBus::PlacementBus(QObject *parent)
    : PlacementBus(QDBusConnection::sessionBus(), QString(), parent)
{
}

PlacementBus::PlacementBus(QString pane, QObject *parent)
    : PlacementBus(QDBusConnection::sessionBus(), std::move(pane), parent)
{
}

PlacementBus::PlacementBus(const QDBusConnection &connection, QObject *parent)
    : PlacementBus(connection, QString(), parent)
{
}

PlacementBus::PlacementBus(const QDBusConnection &connection, QString pane, QObject *parent)
    : QObject(parent), bus_(connection),
      serviceName_(pane == QStringLiteral("explain") ? QStringLiteral("org.atokx3.DetailPlacement.explain") : QString::fromLatin1(kService)),
      objectPath_(pane == QStringLiteral("explain") ? QStringLiteral("/PlacementExplain") : QString::fromLatin1(kPath))
{
}

PlacementBus::~PlacementBus()
{
    stop();
}

bool PlacementBus::start(QString *error)
{
    if (started_) return true;
    if (!bus_.isConnected()) {
        if (error) *error=QStringLiteral("session bus unavailable");
        return false;
    }

    // Watch before the initial owner query so an owner change between the query
    // and the event-loop start is not missed.
    watcher_=new QDBusServiceWatcher(QStringLiteral("org.kde.KWin"), bus_,
                                     QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &newOwner) {
                onKwinOwnerChanged(newOwner);
            });
    kwinOwner_=queryNameOwner(QStringLiteral("org.kde.KWin"));

    // A name that is already owned - including by this very QDBusConnection -
    // is a conflict. Qt returns true for RequestName(ALREADY_OWNER), so an
    // explicit ownership check is required before any cleanup path may call
    // unregisterService().
    if (!queryNameOwner(serviceName_).isEmpty()) {
        delete watcher_;
        watcher_=nullptr;
        if (error) *error=QStringLiteral("placement service name already owned");
        return false;
    }

    // Never queue, replace or steal an existing name. QDBusConnection's
    // convenience registerService uses DontQueueService/DontAllowReplacement;
    // the explicit ownership check above additionally covers ALREADY_OWNER on
    // this very connection.
    if (!bus_.registerService(serviceName_)) {
        delete watcher_;
        watcher_=nullptr;
        if (error) *error=QStringLiteral("placement service name unavailable");
        return false;
    }
    serviceRegistered_=true;
    if (!bus_.registerObject(objectPath_, this,
                             QDBusConnection::ExportScriptableSlots)) {
        bus_.unregisterService(serviceName_);
        serviceRegistered_=false;
        delete watcher_;
        watcher_=nullptr;
        if (error) *error=QStringLiteral("placement object registration failed");
        return false;
    }
    objectRegistered_=true;

    clock_.start();
    timer_=new QTimer(this);
    timer_->setInterval(kPollMs);
    connect(timer_, &QTimer::timeout, this, &PlacementBus::poll);
    timer_->start();
    started_=true;
    return true;
}

void PlacementBus::stop()
{
    if (timer_) {
        timer_->stop();
        delete timer_;
        timer_=nullptr;
    }
    if (watcher_) {
        delete watcher_;
        watcher_=nullptr;
    }
    if (objectRegistered_) {
        bus_.unregisterObject(objectPath_, QDBusConnection::UnregisterNode);
        objectRegistered_=false;
    }
    if (serviceRegistered_) {
        bus_.unregisterService(serviceName_);
        serviceRegistered_=false;
    }
    lease_.clear();
    kwinOwner_.clear();
    hasNotified_=false;
    notified_=QRectF();
    notifiedId_=0;
    started_=false;
}

void PlacementBus::setChangeHandler(ChangeHandler handler)
{
    handler_=std::move(handler);
}

void PlacementBus::setAcceptedHandler(ChangeHandler handler)
{
    acceptedHandler_=std::move(handler);
}

std::optional<QRectF> PlacementBus::current() const
{
    if (!clock_.isValid()) return std::nullopt;
    return lease_.geometry(clock_.elapsed());
}

std::optional<std::uint32_t> PlacementBus::currentWindowId() const
{
    if (!clock_.isValid()) return std::nullopt;
    return lease_.windowId(clock_.elapsed());
}

void PlacementBus::UpdateGeometry(const QString &payload)
{
    // Direct in-process calls have no D-Bus context and must not bypass the
    // authentication below.
    if (!calledFromDBus()) return;
    if (!trustedCaller()) return;

    // Bound the UTF-16 string before converting it to UTF-8 or parsing JSON.
    if (payload.size() > placement_detail::kMaxPayloadBytes) {
        lease_.clear();
        notifyIfChanged();
        return;
    }
    const QByteArray utf8=payload.toUtf8();
    lease_.update(utf8, clock_.elapsed());
    const auto now=clock_.elapsed();
    if(lease_.geometry(now) && lease_.windowId(now)) {
        ++acceptedRevision_;
        notifyIfChanged();
        if(acceptedHandler_) acceptedHandler_();
        return;
    }
    // A fresh-but-unchanged heartbeat does not need a GUI callback; a changed
    // or invalid update (which clears the lease) does.
    notifyIfChanged();
}

bool PlacementBus::trustedCaller() const
{
    if (!calledFromDBus()) return false;
    const QString sender=message().service();
    if (sender.isEmpty()) return false;
    if (kwinOwner_.isEmpty() || sender != kwinOwner_) return false;
    // The watcher is event driven, so a call racing an OwnerChanged event could
    // otherwise compare against a stale cached owner. Confirm the current owner
    // through a bounded query to the local bus daemon before trusting the
    // cached value. This is not an RPC to KWin and never contacts the product.
    if (sender != queryNameOwner(QStringLiteral("org.kde.KWin"))) return false;
    unsigned int uid=0;
    if (!querySenderUid(sender, uid)) return false;
    return uid == static_cast<unsigned int>(::geteuid());
}

QString PlacementBus::queryNameOwner(const QString &name) const
{
    auto request=QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
                                                QStringLiteral("/org/freedesktop/DBus"),
                                                QStringLiteral("org.freedesktop.DBus"),
                                                QStringLiteral("GetNameOwner"));
    request << name;
    const auto reply=bus_.call(request, QDBus::Block, kBusTimeoutMs);
    if (reply.type()!=QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return {};
    return reply.arguments().first().toString();
}

bool PlacementBus::querySenderUid(const QString &uniqueName, unsigned int &uid) const
{
    auto request=QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
                                                QStringLiteral("/org/freedesktop/DBus"),
                                                QStringLiteral("org.freedesktop.DBus"),
                                                QStringLiteral("GetConnectionUnixUser"));
    request << uniqueName;
    const auto reply=bus_.call(request, QDBus::Block, kBusTimeoutMs);
    if (reply.type()!=QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return false;
    bool ok=false;
    const auto value=reply.arguments().first().toUInt(&ok);
    if (!ok) return false;
    uid=value;
    return true;
}

void PlacementBus::onKwinOwnerChanged(const QString &newOwner)
{
    kwinOwner_=newOwner;
    // A lost or replaced owner invalidates every previously trusted value,
    // even if the replacement happens to keep the same UID.
    lease_.clear();
    notifyIfChanged();
}

void PlacementBus::poll()
{
    if (!clock_.isValid()) return;
    if (hasNotified_ && !lease_.geometry(clock_.elapsed())) {
        // Expiry never displays, hides or closes the viewer. An already
        // visible viewer keeps its last authenticated adjacent position; the
        // fixed placement applies again only after a display boundary.
        lease_.clear();
        notifyIfChanged();
    }
}

void PlacementBus::notifyIfChanged()
{
    const qint64 now=clock_.isValid() ? clock_.elapsed() : -1;
    const auto current=now>=0 ? lease_.geometry(now) : std::nullopt;
    const auto currentId=now>=0 ? lease_.windowId(now) : std::nullopt;
    if (current.has_value() && currentId.has_value()) {
        // A new anonymous window id with an unchanged rectangle is a distinct
        // tracking lifecycle and must reach the viewer's metadata trace.
        if (hasNotified_ && notified_==*current && notifiedId_==*currentId) return;
        notified_=*current;
        notifiedId_=*currentId;
        hasNotified_=true;
    } else {
        if (!hasNotified_) return;
        hasNotified_=false;
        notified_=QRectF();
        notifiedId_=0;
    }
    if (handler_) handler_();
}

} // namespace atok::detail
