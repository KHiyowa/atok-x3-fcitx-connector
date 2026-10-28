#include "placement_script.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QFile>
#include <QElapsedTimer>
#include <QThread>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <cstdio>

class Scripting final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.kde.kwin.Scripting")
public slots:
    int loadScript(const QString &path,const QString &plugin) {
        QFile f(path); if(!f.open(QIODevice::ReadOnly)||plugin.isEmpty()) return -1;
        ++loads;
        loaded=plugin; scriptPath=path; return 0;
    }
    bool isScriptLoaded(const QString &plugin) const { return loaded==plugin; }
    bool unloadScript(const QString &plugin) {
        if(loaded!=plugin)return false;
        if(failUnloadOnce){failUnloadOnce=false;return false;}
        loaded.clear(); return true;
    }
public:
    QString loaded,scriptPath;
    int loads=0;
    bool failUnloadOnce=false;
};
class Script final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.kde.kwin.Script")
public: using QObject::QObject;
    bool ran=false;
public slots: void run() { ran=true; }
};
static bool pump(const std::function<bool()> &condition,int ms=3000) {
    QElapsedTimer t; t.start(); while(t.elapsed()<ms){QCoreApplication::processEvents(); if(condition())return true; QThread::msleep(5);} return condition();
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    if(qEnvironmentVariable("ATOK_DETAIL_TEST_PRIVATE_BUS")!="1") return 2;
    auto bus=QDBusConnection::sessionBus(); if(!bus.isConnected()||!bus.registerService("org.kde.KWin")) return 3;
    Scripting api; Script script;
    if(!bus.registerObject("/Scripting",&api,QDBusConnection::ExportAllSlots) ||
       !bus.registerObject("/Scripting/Script0",&script,QDBusConnection::ExportAllSlots)) return 4;
    qputenv("ATOK_DETAIL_KWIN_AUTOSTART","0");
    { atok::detail::PlacementScript disabled(bus); if(disabled.start()) return 10; }
    qunsetenv("ATOK_DETAIL_KWIN_AUTOSTART");
    {
        atok::detail::PlacementScript explanation(bus,QStringLiteral("explain"));
        if(!explanation.start() || !pump([&]{return script.ran;})) return 26;
        QFile f(api.scriptPath);
        if(!f.open(QIODevice::ReadOnly)) return 27;
        const auto source=f.readAll();
        if(!source.contains("org.atokx3.DetailPlacement.explain") ||
           !source.contains("/PlacementExplain")) return 28;
        explanation.stop();
        if(!pump([&]{return api.loaded.isEmpty();})) return 29;
        script.ran=false;
    }
    {
        atok::detail::PlacementScript manager(bus);
        if(!manager.start() || !pump([&]{return script.ran;})) return 5;
        if(api.loaded.isEmpty() || api.scriptPath.isEmpty()) return 6;
        QFile f(api.scriptPath); if(!f.exists()) return 7;
        // A transient unload failure must not leave renewal permanently stuck
        // polling a still-loaded script. Speed up only the production renew
        // timer; no real KWin or wall-clock two-minute wait is involved.
        const int beforeLoads=api.loads;
        if(app.arguments().contains(QStringLiteral("--real-duration"))) {
            QElapsedTimer elapsed; elapsed.start();
            if(!pump([&]{return elapsed.elapsed()>=125000;},128000)) return 16;
            if(api.loads<=beforeLoads || api.loaded.isEmpty()) return 17;
            std::puts("PASS production renewal remains active beyond 120 seconds");
        }
        api.failUnloadOnce=true;
        if(!pump([&]{
            for(auto *timer:manager.findChildren<QTimer *>())
                if(timer->isActive() && timer->interval()>=90000) return true;
            return false;
        })) return 15;
        bool accelerated=false;
        for(auto *timer:manager.findChildren<QTimer *>()) {
            if(timer->isActive() && timer->interval()>=90000) {
                timer->start(30); accelerated=true;
            }
        }
        if(!accelerated || !pump([&]{return api.loads>beforeLoads;},5000)) return 14;
        const auto plugin=api.loaded;
        const int beforeOwnerRestart=api.loads;
        bus.unregisterService("org.kde.KWin");
        api.loaded.clear(); // A real compositor restart destroys its script objects.
        script.ran=false;
        QElapsedTimer ownerGap; ownerGap.start();
        if(!pump([&]{return ownerGap.elapsed()>=50;})) return 20;
        if(!bus.registerService("org.kde.KWin") ||
           !pump([&]{return api.loads>beforeOwnerRestart && script.ran;})) return 21;
        manager.stop();
        if(!pump([&]{return api.loaded.isEmpty();})) return 8;
        if(api.isScriptLoaded(plugin)) return 9;
        const int stoppedLoads=api.loads;
        if(!manager.start() || !pump([&]{return api.loads>stoppedLoads;})) return 18;
        manager.stop();
        if(!pump([&]{return api.loaded.isEmpty();})) return 19;
    }
    // Match viewer stdin-EOF teardown: destruction immediately follows the
    // last event-loop turn, so only an already-issued best-effort call survives.
    script.ran=false;
    auto *manager=new atok::detail::PlacementScript(bus);
    if(!manager->start() || !pump([&]{return script.ran && !api.loaded.isEmpty();})) return 11;
    const auto finalPlugin=api.loaded;
    QPointer<atok::detail::PlacementScript> guard(manager);
    delete manager;
    if(guard || !pump([&]{return api.loaded.isEmpty();})) return 12;
    if(api.isScriptLoaded(finalPlugin)) return 13;
    bus.unregisterService("org.kde.KWin");
    {
        atok::detail::PlacementScript late(bus);
        const int beforeLateOwner=api.loads;
        if(!late.start()) return 22;
        QElapsedTimer gap; gap.start();
        if(!pump([&]{return gap.elapsed()>=50;}) || api.loads!=beforeLateOwner) return 23;
        if(!bus.registerService("org.kde.KWin") ||
           !pump([&]{return api.loads>beforeLateOwner;})) return 24;
        late.stop();
        if(!pump([&]{return api.loaded.isEmpty();})) return 25;
    }
    bus.unregisterObject("/Scripting/Script0"); bus.unregisterObject("/Scripting"); bus.unregisterService("org.kde.KWin");
    std::puts("PASS managed placement private D-Bus lifecycle"); return 0;
}
#include "test_detail_placement_script.moc"
