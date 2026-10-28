// Private-session-bus contract for the optional placement receiver.
//
// The test creates a fake org.kde.KWin owner on the same private bus and a
// second, same-UID connection that must never be trusted. It is run only via
// dbus-run-session (see CMake); it never connects to the host session bus.
#include "placement_bus.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QElapsedTimer>
#include <QThread>
#include <cassert>
#include <cstdio>

using atok::detail::PlacementBus;

namespace {
void spin(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed()<ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
}

// A blocking QDBusConnection::call() in the same thread cannot dispatch the
// incoming method call, so every call here is asynchronous and the event loop
// is spun explicitly.
QDBusMessage dispatch(const QDBusConnection &connection, const QDBusMessage &request)
{
    auto *watcher=new QDBusPendingCallWatcher(connection.asyncCall(request, 5000));
    bool done=false;
    QDBusMessage reply;
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                     [&](QDBusPendingCallWatcher *self) {
                         reply=self->reply();
                         done=true;
                     });
    QElapsedTimer timer;
    timer.start();
    while (!done && timer.elapsed()<5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    if (!done) reply=QDBusMessage::createError(QStringLiteral("org.atokx3.Test.Timeout"),
                                               QStringLiteral("test timeout"));
    delete watcher;
    return reply;
}

QDBusMessage callUpdate(const QDBusConnection &connection, const QByteArray &payload,
                        const QString &service=QStringLiteral("org.atokx3.DetailPlacement"),
                        const QString &path=QStringLiteral("/Placement"))
{
    auto request=QDBusMessage::createMethodCall(service,
                                                path,
                                                QStringLiteral("org.atokx3.DetailPlacement"),
                                                QStringLiteral("UpdateGeometry"));
    request << QString::fromUtf8(payload);
    return dispatch(connection, request);
}

bool sendUpdate(const QDBusConnection &connection, const QByteArray &payload)
{
    const auto reply=callUpdate(connection, payload);
    if (reply.type()!=QDBusMessage::ReplyMessage) {
        std::fprintf(stderr, "UpdateGeometry failed: %s\n",
                     qPrintable(reply.errorMessage()));
        return false;
    }
    return true;
}

const QByteArray kActive=QByteArrayLiteral(
    R"({"version":1,"active":true,"windowId":2,"x":100,"y":200,"width":80,"height":270})");
const QByteArray kActiveOther=QByteArrayLiteral(
    R"({"version":1,"active":true,"windowId":2,"x":600,"y":10,"width":80,"height":200})");
const QByteArray kActiveSameRectNewId=QByteArrayLiteral(
    R"({"version":1,"active":true,"windowId":3,"x":600,"y":10,"width":80,"height":200})");
const QByteArray kInactive=QByteArrayLiteral(R"({"version":1,"active":false})");
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    // Registering the fake org.kde.KWin owner is only safe on a throwaway bus.
    if (qEnvironmentVariable("ATOK_DETAIL_TEST_PRIVATE_BUS")!=QStringLiteral("1")) {
        std::fputs("run only via dbus-run-session with ATOK_DETAIL_TEST_PRIVATE_BUS=1\n", stderr);
        return 2;
    }
    auto bus=QDBusConnection::sessionBus();
    assert(bus.isConnected());
    assert(bus.registerService(QStringLiteral("org.kde.KWin")));

    PlacementBus receiver(bus);
    int changes=0;
    int accepted=0;
    receiver.setChangeHandler([&changes] { ++changes; });
    receiver.setAcceptedHandler([&] { assert(receiver.current()); ++accepted; });
    assert(receiver.acceptedRevision()==0);
    QString error;
    assert(receiver.start(&error));
    assert(receiver.started());
    assert(!receiver.current());
    assert(!receiver.currentWindowId());

    // Only UpdateGeometry is exported on the custom interface; inherited
    // QObject slots and content/lifetime controls must not be reachable.
    {
        auto request=QDBusMessage::createMethodCall(QStringLiteral("org.atokx3.DetailPlacement"),
                                                    QStringLiteral("/Placement"),
                                                    QStringLiteral("org.freedesktop.DBus.Introspectable"),
                                                    QStringLiteral("Introspect"));
        const auto reply=dispatch(bus, request);
        assert(reply.type()==QDBusMessage::ReplyMessage);
        assert(!reply.arguments().isEmpty());
        const QString xml=reply.arguments().first().toString();
        const int begin=xml.indexOf(QStringLiteral("<interface name=\"org.atokx3.DetailPlacement\""));
        const int end=xml.indexOf(QStringLiteral("</interface>"),begin);
        assert(begin>=0 && end>begin);
        const QString custom=xml.mid(begin,end-begin);
        assert(custom.count(QStringLiteral("<method name="))==1);
        assert(custom.contains(QStringLiteral("<method name=\"UpdateGeometry\"")));
        for (const auto &forbidden : {QStringLiteral("display"),QStringLiteral("hide"),
                                      QStringLiteral("reset"),QStringLiteral("delete"),
                                      QStringLiteral("quit"),QStringLiteral("restart")})
            assert(!custom.contains(forbidden,Qt::CaseInsensitive));
    }

    auto untrusted=QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                 QStringLiteral("placement-test-untrusted"));
    assert(untrusted.isConnected());

    // Same UID but not the current KWin owner: no update, no clear, no refresh.
    assert(sendUpdate(untrusted, kInactive));
    assert(!receiver.current());
    assert(receiver.acceptedRevision()==0 && accepted==0);
    assert(sendUpdate(bus, kActive));
    assert(receiver.acceptedRevision()==1 && accepted==1);
    const auto armed=receiver.current();
    assert(armed && *armed==QRectF(100,200,80,270));
    assert(receiver.currentWindowId()==std::optional<std::uint32_t>(2));

    const int armedChanges=changes;
    assert(sendUpdate(untrusted, kActiveOther));
    assert(sendUpdate(untrusted, kInactive));
    assert(receiver.current()==armed);
    assert(receiver.currentWindowId()==std::optional<std::uint32_t>(2));
    assert(changes==armedChanges);
    assert(receiver.acceptedRevision()==1 && accepted==1);

    // A second receiver on the very same connection must not unregister the
    // first instance's name or object while failing to register its own.
    {
        PlacementBus sameConnection(bus);
        QString conflict;
        assert(!sameConnection.start(&conflict));
        assert(!conflict.isEmpty());
    }
    assert(receiver.current()==armed);
    assert(sendUpdate(bus, kActiveOther));
    assert(receiver.current()==QRectF(600,10,80,200));
    assert(receiver.currentWindowId()==std::optional<std::uint32_t>(2));

    // Pane-specific receiver coexists with the legacy name and owns an
    // independent object path/lease; clearing explain cannot clear detail.
    PlacementBus explanation(bus, QStringLiteral("explain"));
    assert(explanation.start());
    assert(callUpdate(bus,kActiveOther,QStringLiteral("org.atokx3.DetailPlacement.explain"),
                      QStringLiteral("/PlacementExplain")).type()==QDBusMessage::ReplyMessage);
    assert(explanation.current()==QRectF(600,10,80,200));
    assert(callUpdate(bus,kInactive,QStringLiteral("org.atokx3.DetailPlacement.explain"),
                      QStringLiteral("/PlacementExplain")).type()==QDBusMessage::ReplyMessage);
    assert(!explanation.current());
    assert(receiver.current()==QRectF(600,10,80,200));
    explanation.stop();

    // The same rectangle with a new anonymous window id is a new tracking
    // lifecycle: the change handler runs even though the geometry is equal,
    // and an identical repeat is still suppressed.
    const int beforeIdChange=changes;
    assert(sendUpdate(bus, kActiveSameRectNewId));
    assert(receiver.current()==QRectF(600,10,80,200));
    assert(receiver.currentWindowId()==std::optional<std::uint32_t>(3));
    assert(changes==beforeIdChange+1);
    const int afterIdChange=changes;
    const auto beforeHeartbeat=receiver.acceptedRevision();
    const int beforeAccepted=accepted;
    assert(sendUpdate(bus, kActiveSameRectNewId));
    assert(changes==afterIdChange);
    assert(receiver.acceptedRevision()==beforeHeartbeat+1 && accepted==beforeAccepted+1);

    // A receiver on another connection is a normal well-known-name conflict.
    {
        PlacementBus otherConnection(untrusted);
        QString conflict;
        assert(!otherConnection.start(&conflict));
    }
    assert(receiver.current()==QRectF(600,10,80,200));

    // Direct local invocation must not bypass the D-Bus sender checks.
    const auto beforeLocal=receiver.acceptedRevision();
    receiver.UpdateGeometry(QString::fromLatin1(kActive));
    receiver.UpdateGeometry(QString::fromLatin1(kInactive));
    assert(receiver.acceptedRevision()==beforeLocal);
    assert(receiver.current()==QRectF(600,10,80,200));

    // The untrusted update above must not have renewed the lease: expiry is
    // measured from the last authenticated update only.
    spin(1000);
    assert(sendUpdate(untrusted, kActive));
    spin(700);
    assert(!receiver.current());
    assert(!receiver.currentWindowId());

    // Malformed authenticated traffic clears the previous lease.
    assert(sendUpdate(bus, kActive));
    assert(receiver.current());
    assert(receiver.currentWindowId()==std::optional<std::uint32_t>(2));
    const auto beforeMalformed=receiver.acceptedRevision();
    assert(sendUpdate(bus, QByteArrayLiteral(R"({"version":1,"active":true})")));
    assert(!receiver.current());
    assert(!receiver.currentWindowId());
    assert(receiver.acceptedRevision()==beforeMalformed);
    assert(sendUpdate(bus, kInactive));
    assert(receiver.acceptedRevision()==beforeMalformed);

    // Owner loss or replacement invalidates the trusted lease through the
    // watcher, even though the replacement may keep the same UID.
    assert(sendUpdate(bus, kActive));
    assert(receiver.current());
    assert(receiver.currentWindowId()==std::optional<std::uint32_t>(2));
    assert(bus.unregisterService(QStringLiteral("org.kde.KWin")));
    spin(300);
    assert(!receiver.current());
    assert(!receiver.currentWindowId());

    assert(bus.registerService(QStringLiteral("org.kde.KWin")));
    spin(300);
    assert(sendUpdate(bus, kActive));
    assert(receiver.current());
    assert(receiver.currentWindowId()==std::optional<std::uint32_t>(2));

    receiver.stop();
    assert(!receiver.started());
    bus.unregisterService(QStringLiteral("org.kde.KWin"));
    QDBusConnection::disconnectFromBus(QStringLiteral("placement-test-untrusted"));
    std::puts("PASS placement bus authentication, conflict, expiry and cleanup");
    return 0;
}
