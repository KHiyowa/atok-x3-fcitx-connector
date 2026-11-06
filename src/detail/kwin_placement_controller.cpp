#include "kwin_placement_controller.h"
#include "placement_policy.h"
#include <QGuiApplication>
#include <QCoreApplication>
#include <QScreen>
#include <cmath>
#include <cstdio>

namespace atok::detail {
PlacementDecision decidePlacement(const PlacementSnapshot &snapshot, bool boundarySet,
        std::uint64_t boundaryRevision, const std::vector<PlacementScreen> &screens, const QSizeF &size)
{
    PlacementDecision out;
    const bool lease=snapshot.lease.has_value() && (!boundarySet || snapshot.acceptedRevision>boundaryRevision);
    if (lease && snapshot.windowId) out.windowId=*snapshot.windowId;
    if (!lease) return out;
    if (screens.size()!=1) { out.reason="multiple-screens"; return out; }
    const auto desktop=adjacentPlacement(*snapshot.lease,screens[0].workArea,size);
    if (!desktop) { out.reason="no-fit"; return out; }
    out.placed=true; out.local=*desktop-screens[0].origin; out.reason="lease"; return out;
}
KWinPlacementController::KWinPlacementController(QString pane,QObject *parent)
    : KWinPlacementController(QDBusConnection::sessionBus(),std::move(pane),parent) {}
KWinPlacementController::KWinPlacementController(const QDBusConnection &connection,QString pane,QObject *parent)
    : QObject(parent),pane_(pane),bus_(std::make_unique<PlacementBus>(connection,std::move(pane),this)) {}
KWinPlacementController::~KWinPlacementController() { stop(); }
bool KWinPlacementController::start(QString *error,bool manageScript) {
    manageScript_=manageScript;
    bus_->setChangeHandler([this]{ if(changed_) changed_(); });
    bus_->setAcceptedHandler([this]{ if(accepted_) accepted_(); });
    if (!bus_->start(error)) return false;
    auto *gui=qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (manageScript_ && gui && gui->platformName().contains(QStringLiteral("wayland"))) {
        script_=std::make_unique<PlacementScript>(pane_,this); script_->start();
    }
    attachScreenSignals(); return true;
}
void KWinPlacementController::stop() {
    for (const auto &c:screenConnections_) QObject::disconnect(c);
    screenConnections_.clear(); boundarySet_=false; boundaryRevision_=0;
    if(script_) { script_->stop(); script_.reset(); }
    if(bus_) { bus_->setChangeHandler({}); bus_->setAcceptedHandler({}); bus_->stop(); }
}
bool KWinPlacementController::started() const { return bus_ && bus_->started(); }
std::uint64_t KWinPlacementController::acceptedRevision() const { return bus_?bus_->acceptedRevision():0; }
void KWinPlacementController::setChangedHandler(Handler h) { changed_=std::move(h); }
void KWinPlacementController::setAcceptedHandler(Handler h) { accepted_=std::move(h); }
void KWinPlacementController::beginFirstShowBoundary() { boundaryRevision_=acceptedRevision(); boundarySet_=true; }
void KWinPlacementController::clearFirstShowBoundary() { boundarySet_=false; }
bool KWinPlacementController::leaseAfterBoundary() const { return !boundarySet_ || acceptedRevision()>boundaryRevision_; }
PlacementSnapshot KWinPlacementController::snapshot() const {
    PlacementSnapshot s; if(bus_) { s.lease=bus_->current(); s.windowId=bus_->currentWindowId(); s.acceptedRevision=bus_->acceptedRevision(); } return s;
}
PlacementDecision KWinPlacementController::decision(const std::vector<PlacementScreen> &screens,const QSizeF &size) const {
    return decidePlacement(snapshot(),boundarySet_,boundaryRevision_,screens,size);
}
PlacementDecision KWinPlacementController::decision(const QSizeF &size) {
    std::vector<PlacementScreen> screens;
    auto *gui=qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if(gui) for(auto *screen:gui->screens()) if(screen) screens.push_back({screen->availableGeometry(),screen->geometry().topLeft()});
    const auto current=snapshot();
    const auto result=decidePlacement(current,boundarySet_,boundaryRevision_,screens,size);
    traceDecision(result,current,screens,size);
    return result;
}
bool KWinPlacementController::placementReady(const QSizeF &size) const {
    if(!leaseAfterBoundary() || !bus_) return false;
    const auto lease=bus_->current();
    if(!lease) return false;
    auto *gui=qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if(!gui) return false;
    std::vector<PlacementScreen> screens;
    for(auto *screen:gui->screens()) if(screen) screens.push_back({screen->availableGeometry(),screen->geometry().topLeft()});
    return decidePlacement(snapshot(),boundarySet_,boundaryRevision_,screens,size).placed;
}
void KWinPlacementController::setTraceContext(bool enabled,const char *backend) { traceEnabled_=enabled; backend_=QString::fromLatin1(backend?backend:"unknown"); }
void KWinPlacementController::clearTraceSample() { lastTrace_.clear(); }
void KWinPlacementController::traceBusUnavailable(const QSizeF &size) {
    if(!traceEnabled_) return;
    PlacementDecision d; d.reason="bus-unavailable";
    traceDecision(d,{}, {},size);
}
void KWinPlacementController::traceDecision(const PlacementDecision &d,const PlacementSnapshot &snapshot,
        const std::vector<PlacementScreen> &screens,const QSizeF &size) {
    if(!traceEnabled_) return;
    const bool visibleLease=snapshot.lease && (!boundarySet_ || snapshot.acceptedRevision>boundaryRevision_);
    const QRectF *candidate=visibleLease ? &*snapshot.lease : nullptr;
    const QRectF *work=screens.size()==1 ? &screens.front().workArea : nullptr;
    auto finite=[](double value){return std::isfinite(value)?value:0.0;};
    char line[1024];
    std::snprintf(line,sizeof line,
        "ATOK detail component=viewer event=placement status=%s reason=%s backend=%s source=kwin "
        "window_id=%u candidate_x=%.2f candidate_y=%.2f candidate_width=%.2f candidate_height=%.2f "
        "work_x=%.2f work_y=%.2f work_width=%.2f work_height=%.2f viewer_width=%.2f viewer_height=%.2f margin_x=%.2f margin_y=%.2f\n",
        d.placed?"adjacent":"fixed",d.reason,backend_.toLatin1().constData(),static_cast<unsigned>(visibleLease?snapshot.windowId.value_or(0):0),
        candidate?finite(candidate->x()):0.0,candidate?finite(candidate->y()):0.0,candidate?finite(candidate->width()):0.0,candidate?finite(candidate->height()):0.0,
        work?finite(work->x()):0.0,work?finite(work->y()):0.0,work?finite(work->width()):0.0,work?finite(work->height()):0.0,
        finite(size.width()),finite(size.height()),finite(d.placed?d.local.x():12),finite(d.placed?d.local.y():12));
    const QString key=QString::fromLatin1(line); if(lastTrace_==key) return; lastTrace_=key;
    std::fputs(line,stderr); std::fflush(stderr);
}
void KWinPlacementController::attachScreenSignals() {
    auto *gui=qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!gui) return;
    for (const auto &c:screenConnections_) QObject::disconnect(c);
    screenConnections_.clear();
    for (QScreen *screen:QGuiApplication::screens()) if(screen) {
        screenConnections_.push_back(QObject::connect(screen,&QScreen::geometryChanged,this,[this]{ attachScreenSignals(); if(changed_) changed_(); }));
        screenConnections_.push_back(QObject::connect(screen,&QScreen::availableGeometryChanged,this,[this]{ if(changed_) changed_(); }));
    }
    screenConnections_.push_back(QObject::connect(gui,&QGuiApplication::screenAdded,this,[this](QScreen *){ attachScreenSignals(); if(changed_) changed_(); }));
    screenConnections_.push_back(QObject::connect(gui,&QGuiApplication::screenRemoved,this,[this](QScreen *){ attachScreenSignals(); if(changed_) changed_(); }));
}
}
