// A throwaway session bus only; no host compositor, display or product data.
#include "kwin_placement_controller.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QElapsedTimer>
#include <QThread>
#include <QTemporaryFile>
#include <array>
#include <cassert>
#include <cstdio>
#include <unistd.h>

using namespace atok::detail;

static void spin(int ms) {
    QElapsedTimer timer;
    timer.start();
    while(timer.elapsed()<ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);
        QThread::msleep(2);
    }
}

static void send(const QDBusConnection &bus,const QByteArray &payload,bool explain=false) {
    auto request=QDBusMessage::createMethodCall(
        explain ? QStringLiteral("org.atokx3.DetailPlacement.explain")
                : QStringLiteral("org.atokx3.DetailPlacement"),
        explain ? QStringLiteral("/PlacementExplain") : QStringLiteral("/Placement"),
        QStringLiteral("org.atokx3.DetailPlacement"),QStringLiteral("UpdateGeometry"));
    request << QString::fromUtf8(payload);
    QDBusPendingCallWatcher watcher(bus.asyncCall(request,5000));
    QElapsedTimer timeout;
    timeout.start();
    while(!watcher.isFinished() && timeout.elapsed()<5000) spin(2);
    assert(watcher.isFinished());
    assert(watcher.reply().type()==QDBusMessage::ReplyMessage);
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(qEnvironmentVariable("ATOK_DETAIL_TEST_PRIVATE_BUS")!=QStringLiteral("1")) return 2;
    qputenv("ATOK_DETAIL_KWIN_AUTOSTART","0");
    auto bus=QDBusConnection::sessionBus();
    assert(bus.isConnected() && bus.registerService(QStringLiteral("org.kde.KWin")));
    const QByteArray active=R"({"version":1,"active":true,"windowId":2,"x":100,"y":200,"width":80,"height":270})";
    const QByteArray inactive=R"({"version":1,"active":false})";
    const std::vector<PlacementScreen> screens{{QRectF(0,0,1280,720),QPointF(0,0)}};
    const QSizeF size(560,420);

    KWinPlacementController detail(bus,QString());
    int changes=0,accepted=0;
    detail.setChangedHandler([&]{ ++changes; });
    detail.setAcceptedHandler([&]{ ++accepted; });
    assert(detail.start() && detail.started());
    assert(!detail.decision(screens,size).placed);
    send(bus,active);
    assert(detail.acceptedRevision()==1 && accepted==1);
    assert(detail.decision(screens,size).placed);
    const auto beforeHeartbeat=changes;
    detail.beginFirstShowBoundary();
    assert(!detail.leaseAfterBoundary() && !detail.decision(screens,size).placed);
    {
        // Diagnostics must describe the filtered decision, not leak an old
        // geometry into a no-lease record. Repeats dedup until a new sample.
        QTemporaryFile capture;
        assert(capture.open());
        std::fflush(stderr);
        const int saved=::dup(STDERR_FILENO);
        assert(saved>=0 && ::dup2(capture.handle(),STDERR_FILENO)>=0);
        detail.setTraceContext(true,"layer");
        detail.clearTraceSample();
        detail.decision(size);
        detail.decision(size);
        detail.clearTraceSample();
        detail.decision(size);
        detail.setTraceContext(false,"layer");
        std::fflush(stderr);
        assert(::dup2(saved,STDERR_FILENO)>=0);
        ::close(saved);
        assert(capture.seek(0));
        const auto output=capture.readAll();
        assert(output.count("event=placement")==2);
        assert(output.count("reason=no-lease")==2);
        assert(output.count("window_id=0")==2);
        assert(output.count("candidate_x=0.00 candidate_y=0.00 candidate_width=0.00 candidate_height=0.00")==2);
    }
    assert(!detail.leaseAfterBoundary()); // resetting diagnostics does not reset the display epoch
    send(bus,active);
    assert(detail.acceptedRevision()==2 && accepted==2 && changes==beforeHeartbeat);
    assert(detail.leaseAfterBoundary() && detail.decision(screens,size).placed);
    detail.clearFirstShowBoundary();

    auto untrusted=QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                               QStringLiteral("controller-untrusted"));
    assert(untrusted.isConnected());
    send(untrusted,inactive);
    assert(detail.acceptedRevision()==2 && detail.decision(screens,size).placed);
    send(bus,QByteArrayLiteral(R"({"version":1,"active":true})"));
    assert(!detail.decision(screens,size).placed && detail.acceptedRevision()==2);
    send(bus,active);
    spin(1700);
    assert(!detail.decision(screens,size).placed); // lease expiry survives extraction
    send(bus,active);

    KWinPlacementController explain(bus,QStringLiteral("explain"));
    assert(explain.start());
    send(bus,active,true);
    assert(explain.decision(screens,size).placed);
    send(bus,inactive,true);
    assert(!explain.decision(screens,size).placed && detail.decision(screens,size).placed);

    assert(bus.unregisterService(QStringLiteral("org.kde.KWin")));
    spin(300);
    assert(!detail.decision(screens,size).placed);
    assert(bus.registerService(QStringLiteral("org.kde.KWin")));
    spin(300);
    send(untrusted,active);
    assert(!detail.decision(screens,size).placed);
    send(bus,active);
    assert(detail.decision(screens,size).placed);

    detail.beginFirstShowBoundary();
    detail.stop();
    explain.stop();
    assert(!detail.started() && !explain.started());
    assert(detail.leaseAfterBoundary()); // a stopped controller owns no display epoch
    assert(!detail.decision(screens,size).placed);
    // Stop must release receiver service/path ownership for a replacement.
    KWinPlacementController replacement(bus,QString());
    assert(replacement.start());
    assert(!replacement.decision(screens,size).placed);
    replacement.stop();
    // Destruction with an active lease must stop receivers before callback
    // captures are destroyed. A non-small functor exposes stale callbacks to
    // ASan, rather than relying on the implementation's small-object storage.
    {
        KWinPlacementController automatic(bus,QString());
        const std::array<int,64> captured{42};
        automatic.setChangedHandler([captured] { assert(captured[0]==42); });
        assert(automatic.start());
        send(bus,active);
        assert(automatic.decision(screens,size).placed);
    }
    KWinPlacementController afterDestruction(bus,QString());
    assert(afterDestruction.start());
    afterDestruction.stop();
    bus.unregisterService(QStringLiteral("org.kde.KWin"));
    QDBusConnection::disconnectFromBus(QStringLiteral("controller-untrusted"));
}
