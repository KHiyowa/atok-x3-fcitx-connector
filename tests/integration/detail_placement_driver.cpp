// Private-bus test peer only. Never installed or used by the runtime viewer.
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QSocketNotifier>
#include <QByteArray>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if (qEnvironmentVariable("ATOK_DETAIL_TEST_PRIVATE_BUS")!="1" || argc!=2) return 2;
    const bool owner=QByteArray(argv[1])=="--owner";
    if (!owner && QByteArray(argv[1])!="--untrusted") return 2;
    auto bus=QDBusConnection::sessionBus();
    if (!bus.isConnected() || (owner && !bus.registerService(QStringLiteral("org.kde.KWin")))) return 3;
    std::puts(owner?"OWNER":"UNTRUSTED"); std::fflush(stdout);
    QByteArray pending;
    QSocketNotifier notifier(STDIN_FILENO,QSocketNotifier::Read);
    QObject::connect(&notifier,&QSocketNotifier::activated,&app,[&] {
        char buffer[1024];
        const auto n=::read(STDIN_FILENO,buffer,sizeof(buffer));
        if (n<=0) { notifier.setEnabled(false); app.quit(); return; }
        pending.append(buffer,static_cast<int>(n));
        if (pending.size()>4096) { app.exit(4); return; }
        int end;
        while ((end=pending.indexOf('\n'))>=0) {
            const auto payload=pending.left(end); pending.remove(0,end+1);
            if (payload.size()>1024) { app.exit(4); return; }
            auto request=QDBusMessage::createMethodCall(QStringLiteral("org.atokx3.DetailPlacement"),
                QStringLiteral("/Placement"),QStringLiteral("org.atokx3.DetailPlacement"),QStringLiteral("UpdateGeometry"));
            request.setArguments({QString::fromUtf8(payload)});
            auto *watcher=new QDBusPendingCallWatcher(bus.asyncCall(request,2000),&app);
            QObject::connect(watcher,&QDBusPendingCallWatcher::finished,&app,[](QDBusPendingCallWatcher *done) {
                std::puts(done->isError()?"ERROR":"SENT"); std::fflush(stdout); done->deleteLater();
            });
        }
    });
    return app.exec();
}
