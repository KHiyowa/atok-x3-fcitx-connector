#include "placement_script.h"
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QDir>
#include <QUuid>
#include <QVariantList>
#include <QTemporaryFile>
#include <QTimer>
#include <unistd.h>

namespace atok::detail {
namespace {
constexpr auto service="org.kde.KWin";
constexpr auto scriptingPath="/Scripting";
constexpr auto scriptingInterface="org.kde.kwin.Scripting";
constexpr auto scriptInterface="org.kde.kwin.Script";
constexpr int timeoutMs=2500;
constexpr int renewMs=100000; // Manual probe retains its independent 120s deadline.
}
PlacementScript::PlacementScript(QObject *p) : PlacementScript(QDBusConnection::sessionBus(),QString(),p) {}
PlacementScript::PlacementScript(QString pane,QObject *p) : PlacementScript(QDBusConnection::sessionBus(),std::move(pane),p) {}
PlacementScript::PlacementScript(const QDBusConnection &b,QObject *p) : PlacementScript(b,QString(),p) {}
PlacementScript::PlacementScript(const QDBusConnection &b,QString pane,QObject *p) : QObject(p),bus_(b),pane_(std::move(pane)) {
    retryTimer_=new QTimer(this); retryTimer_->setSingleShot(true);
    connect(retryTimer_,&QTimer::timeout,this,&PlacementScript::retry);
    renewTimer_=new QTimer(this); renewTimer_->setSingleShot(true);
    connect(renewTimer_,&QTimer::timeout,this,[this]{ if(state_==State::Active) unload(); });
    serviceWatcher_=new QDBusServiceWatcher(QString::fromLatin1(service),bus_,QDBusServiceWatcher::WatchForOwnerChange,this);
    connect(serviceWatcher_,&QDBusServiceWatcher::serviceOwnerChanged,this,
            [this](const QString &,const QString &,const QString &o){ ownerChanged(o); });
}
PlacementScript::~PlacementScript(){ stop(); }
bool PlacementScript::start(){
    if(qEnvironmentVariable("ATOK_DETAIL_KWIN_AUTOSTART")=="0" || !bus_.isConnected()) return false;
    if(enabled_) return true;
    enabled_=true; stopping_=false; retryCount_=0;
    // Let an in-flight unload finish under its original epoch; its completion
    // will transition to Waiting and schedule the next load safely.
    if(state_==State::Unloading) return true;
    ++epoch_;
    const auto requestEpoch=epoch_;
    auto q=QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),QStringLiteral("/org/freedesktop/DBus"),QStringLiteral("org.freedesktop.DBus"),QStringLiteral("GetNameOwner"));
    q.setArguments({QString::fromLatin1(service)});
    auto *w=new QDBusPendingCallWatcher(bus_.asyncCall(q,timeoutMs),this);
    connect(w,&QDBusPendingCallWatcher::finished,this,[this,requestEpoch](QDBusPendingCallWatcher *done){
        QDBusPendingReply<QString> r(*done); done->deleteLater(); if(!enabled_) return;
        if(requestEpoch!=epoch_) return;
        ownerChanged(r.isError()?QString():r.value());
    });
    return true;
}
void PlacementScript::stop(){
    enabled_=false; stopping_=true; ++epoch_; retryTimer_->stop(); renewTimer_->stop();
    if(state_==State::Active || state_==State::Starting || state_==State::Loading || state_==State::Unloading) unload();
    else { state_=State::Stopped; if(scriptFile_) { delete scriptFile_; scriptFile_=nullptr; } }
}
void PlacementScript::ownerChanged(const QString &o){
    if(o==owner_) {
        // GetNameOwner is also the initial/restart handshake. A stop/start
        // cycle can retain the same owner, so don't require an owner change
        // notification to resume a stopped manager.
        if(enabled_ && state_==State::Stopped && !owner_.isEmpty()) {
            state_=State::Waiting;
            retryTimer_->start(0);
        }
        return;
    }
    ++epoch_; owner_=o; retryTimer_->stop(); renewTimer_->stop();
    // Old-owner replies are now inert. Never send cleanup to a replacement owner.
    scriptId_=-1; running_=false; state_=enabled_ ? State::Waiting : State::Stopped;
    if(scriptFile_){ delete scriptFile_; scriptFile_=nullptr; }
    if(enabled_ && !owner_.isEmpty()) retryTimer_->start(0);
}
void PlacementScript::retry(){
    if(state_==State::Unloading && !owner_.isEmpty() && !plugin_.isEmpty()) {
        auto m=QDBusMessage::createMethodCall(owner_,QString::fromLatin1(scriptingPath),QString::fromLatin1(scriptingInterface),QStringLiteral("isScriptLoaded"));
        m.setArguments({plugin_}); const auto e=epoch_; const auto o=owner_;
        auto *c=new QDBusPendingCallWatcher(bus_.asyncCall(m,timeoutMs),this);
        connect(c,&QDBusPendingCallWatcher::finished,this,[this,e,o](QDBusPendingCallWatcher *w){
            QDBusPendingReply<bool> r(*w); w->deleteLater(); if(e!=epoch_||o!=owner_) return;
            if(!r.isError()&&!r.value()){scriptId_=-1;running_=false;unloadAttempts_=0;state_=enabled_?State::Waiting:State::Stopped;if(scriptFile_){delete scriptFile_;scriptFile_=nullptr;}if(enabled_)retryTimer_->start(0);}
            else { unloadAttempts_=0; unload(); }
        }); return;
    }
    if(!enabled_ || owner_.isEmpty() || state_==State::Loading || state_==State::Starting || state_==State::Active || state_==State::Unloading) return;
    if(retryCount_>=8){ retryCount_=0; retryTimer_->start(30000); return; }
    ++retryCount_; load();
}
void PlacementScript::load(){
    if(!enabled_ || owner_.isEmpty()) return;
    auto query=QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),QStringLiteral("/org/freedesktop/DBus"),QStringLiteral("org.freedesktop.DBus"),QStringLiteral("GetConnectionUnixUser"));
    query.setArguments({owner_}); const auto e=epoch_; const auto o=owner_;
    auto *uidWatcher=new QDBusPendingCallWatcher(bus_.asyncCall(query,timeoutMs),this);
    connect(uidWatcher,&QDBusPendingCallWatcher::finished,this,[this,e,o](QDBusPendingCallWatcher *done){
        QDBusPendingReply<uint> uid(*done); done->deleteLater(); if(e!=epoch_||o!=owner_||!enabled_) return;
        if(uid.isError() || uid.value()!=static_cast<uint>(::geteuid())) { state_=State::Waiting; retryTimer_->start(30000); return; }
        loadVerified();
    });
}
void PlacementScript::loadVerified(){
    if(!enabled_ || owner_.isEmpty()) return;
    QFile source(QStringLiteral(":/kwin/kwin_detail_placement.js"));
    if(!source.open(QIODevice::ReadOnly)) { retryTimer_->start(30000); return; }
    QByteArray script=source.readAll();
    if (pane_==QStringLiteral("explain"))
        script.replace("var DEST = 'org.atokx3.DetailPlacement';",
                       "var DEST = 'org.atokx3.DetailPlacement.explain';")
              .replace("var PATH = '/Placement';", "var PATH = '/PlacementExplain';");
    auto *tmp=new QTemporaryFile(QDir::tempPath()+QStringLiteral("/atok-detail-XXXXXX.js"),this);
    tmp->setAutoRemove(true); if(!tmp->open() || !tmp->setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner) || tmp->write(script)<0 || !tmp->flush()) { delete tmp; retryTimer_->start(30000); return; }
    scriptFile_=tmp; plugin_=QStringLiteral("org.atokx3.detail.")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto check=QDBusMessage::createMethodCall(owner_,QString::fromLatin1(scriptingPath),QString::fromLatin1(scriptingInterface),QStringLiteral("isScriptLoaded"));
    check.setArguments({plugin_}); const auto e=epoch_; const auto o=owner_;
    auto *preflight=new QDBusPendingCallWatcher(bus_.asyncCall(check,timeoutMs),this);
    connect(preflight,&QDBusPendingCallWatcher::finished,this,[this,e,o](QDBusPendingCallWatcher *done){
        QDBusPendingReply<bool> loaded(*done); done->deleteLater(); if(e!=epoch_||o!=owner_||!enabled_) return;
        if(loaded.isError() || loaded.value()) { if(scriptFile_){delete scriptFile_;scriptFile_=nullptr;} state_=State::Waiting; retryTimer_->start(1000); return; }
        state_=State::Loading;
        issue(QStringLiteral("loadScript"),{scriptFile_->fileName(),plugin_},timeoutMs,e,o);
    });
}
QString PlacementScript::scriptObject(int id) const { return QStringLiteral("/Scripting/Script")+QString::number(id); }
void PlacementScript::issue(const QString &method,const QVariantList &args,int timeout,quint64 e,const QString &o){
    QString path=QString::fromLatin1(scriptingPath), iface=QString::fromLatin1(scriptingInterface);
    if(method=="run") { path=scriptObject(scriptId_); iface=QString::fromLatin1(scriptInterface); }
    auto m=QDBusMessage::createMethodCall(o,path,iface,method); m.setArguments(args);
    auto *w=new QDBusPendingCallWatcher(bus_.asyncCall(m,timeout),this);
    connect(w,&QDBusPendingCallWatcher::finished,this,[this,method,e,o](QDBusPendingCallWatcher *done){ finished(done,method,e,o); });
}
void PlacementScript::finished(QDBusPendingCallWatcher *w,QString method,quint64 e,QString o){
    w->deleteLater();
    if(e!=epoch_ || o!=owner_) return;
    if(method=="loadScript"){
        QDBusPendingReply<int> intReply(*w);
        if(intReply.isError()){ state_=State::Active; unload(); return; }
        if(intReply.value()<0){ state_=State::Waiting; if(scriptFile_){delete scriptFile_;scriptFile_=nullptr;} retryTimer_->start(1000); return; }
        scriptId_=intReply.value(); state_=State::Starting;
        issue(QStringLiteral("run"),{},timeoutMs,e,o); return;
    }
    if(method=="run"){
        QDBusPendingReply<> voidReply(*w);
        if(voidReply.isError() || stopping_ || !enabled_){ state_=State::Active; unload(); return; }
        running_=true; state_=State::Active; retryCount_=0; renewTimer_->start(renewMs);
        if(scriptFile_){delete scriptFile_;scriptFile_=nullptr;} return;
    }
    if(method=="unloadScript"){
        // unloadScript is deleteLater(); don't overlap instances until its name is gone.
        auto m=QDBusMessage::createMethodCall(o,QString::fromLatin1(scriptingPath),QString::fromLatin1(scriptingInterface),QStringLiteral("isScriptLoaded"));
        m.setArguments({plugin_}); auto *check=new QDBusPendingCallWatcher(bus_.asyncCall(m,timeoutMs),this);
        connect(check,&QDBusPendingCallWatcher::finished,this,[this,e,o](QDBusPendingCallWatcher *c){
            QDBusPendingReply<bool> r(*c); c->deleteLater(); if(e!=epoch_ || o!=owner_) return;
            if(!r.isError() && !r.value()){ scriptId_=-1; running_=false; unloadAttempts_=0; if(scriptFile_){delete scriptFile_;scriptFile_=nullptr;} state_=enabled_&&!stopping_?State::Waiting:State::Stopped; if(enabled_&&!stopping_) retryTimer_->start(0); return; }
            state_=State::Unloading;
            if(++unloadAttempts_<=8) unload(); else retryTimer_->start(5000);
        }); return;
    }
}
void PlacementScript::unload(){
    renewTimer_->stop();
    if(owner_.isEmpty() || plugin_.isEmpty()){ state_=State::Stopped; return; }
    state_=State::Unloading; const auto e=epoch_; const auto o=owner_;
    ++unloadAttempts_;
    if(unloadAttempts_>8) { retryTimer_->start(5000); return; }
    issue(QStringLiteral("unloadScript"),{plugin_},timeoutMs,e,o);
}
}
