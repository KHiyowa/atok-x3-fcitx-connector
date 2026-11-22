// Exercise the actual viewer's first-map orchestration without a compositor.
#define ATOK_DETAIL_VIEWER_TESTING 1
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <cassert>
#include <QEventLoop>

static QJsonObject display(int generation) {
    return {{"version",1},{"action","display"},{"token",QString::number(generation)},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",generation},{"ordinal",1},{"dictionaryId","homonym"}}},
        {"format","plain"},{"kind","用例"},{"heading",QString::number(generation)},
        {"dictionaries",QJsonArray{QJsonObject{{"id","homonym"},{"name","用例"},{"body","本文"}}}}};
}
static QJsonObject electronicRoot(int generation,const QString &id="electronic:1",
                                  const QString &target="electronic") {
    return {{"version",1},{"action","display"},{"token",QString::number(generation)},
        {"scope","detail"},{"applyAck",true},{"pageToken","span-page-root"},
        {"revision",1},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",generation},{"ordinal",target=="span"?0:1},{"dictionaryId",id},
            {"targetKind",target}}},
        {"format","plain"},{"kind","辞典"},{"heading","root"},
        {"dictionaries",QJsonArray{
            QJsonObject{{"id",id},{"name","辞典"},{"body","本文"}},
            QJsonObject{{"id","electronic:2"},{"name","辞典2"},{"body","本文2"}}}}};
}
static QJsonObject spanRoot(int generation) {
    auto result=electronicRoot(generation,"span-only:0","span");
    auto identity=result["identity"].toObject();
    result["identity"]=identity;
    return result;
}
static void wait(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms,&loop,&QEventLoop::quit);
    loop.exec();
}
class ShowObserver final : public QObject {
public:
    int shows=0;
    bool applied=false;
    bool eventFilter(QObject *, QEvent *event) override {
        if(event->type()==QEvent::Show) { assert(applied); ++shows; }
        return false;
    }
};
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    QJsonArray acks;
    Viewer viewer({},[&](const QJsonObject &o) { acks.append(o); return true; });
    ShowObserver observer;
    viewer.installEventFilter(&observer);
    bool ready=false;
    viewer.testConfigureFirstShow([&]{ observer.applied=true; return ready; },80);
    assert(viewer.message(display(1)));
    assert(!viewer.isVisible() && observer.shows==0);
    wait(10);
    assert(!viewer.isVisible());
    observer.applied=false; ready=true;
    viewer.testNotifyFirstShowPlacement();
    assert(viewer.isVisible() && observer.shows==1);
    viewer.message(display(2));
    assert(viewer.isVisible() && observer.shows==1); // no remap on content update

    viewer.hide(); ready=false; observer.applied=false;
    assert(viewer.message(display(3)));
    assert(!viewer.isVisible());
    viewer.hide(); // already hidden: must still cancel pending first show
    ready=true; viewer.testNotifyFirstShowPlacement(); wait(100);
    assert(!viewer.isVisible() && observer.shows==1);

    ready=false; observer.applied=false;
    viewer.message(display(4));
    viewer.close();
    ready=true; viewer.testNotifyFirstShowPlacement(); wait(100);
    assert(!viewer.isVisible() && observer.shows==1);

    ready=false; observer.applied=false;
    viewer.message(display(5));
    assert(!viewer.message(QJsonObject{})); // malformed input cancels too
    ready=true; viewer.testNotifyFirstShowPlacement(); wait(100);
    assert(!viewer.isVisible() && observer.shows==1);

    ready=false; observer.applied=false;
    viewer.message(display(6));
    wait(50);
    viewer.message(display(7)); // latest contents, original deadline
    wait(50);
    assert(viewer.isVisible() && observer.shows==2);
    bool latest=false;
    for(auto *label:viewer.findChildren<QLabel*>()) latest|=label->text()==QStringLiteral("7");
    assert(latest);
    wait(100);
    assert(observer.shows==2);
    viewer.hide();
    ready=true; observer.applied=false;
    viewer.message(display(8));
    assert(viewer.isVisible() && observer.shows==3);
    viewer.hide(); ready=false;
    viewer.message(display(9));
    auto identity=display(10)["identity"].toObject();
    identity["ordinal"]=0;
    assert(viewer.message(QJsonObject{{"version",1},{"action","hide"},{"identity",identity}}));
    ready=true; viewer.testNotifyFirstShowPlacement(); wait(100);
    assert(!viewer.isVisible() && observer.shows==3);

    // The first-show gate must acknowledge a type-22 electronic root only
    // after the window is actually shown. It must not broaden q26/span-only
    // acknowledgement to ordinary candidate displays.
    viewer.hide(); ready=false; observer.applied=false;
    assert(viewer.message(electronicRoot(20,"electronic:1","span")));
    assert(acks.isEmpty());
    assert(!viewer.isVisible());
    ready=true; observer.applied=true; viewer.testNotifyFirstShowPlacement();
    assert(viewer.isVisible());
    assert(acks.size()==1);
    auto ack=acks[0].toObject();
    assert(ack["action"]=="navigation-applied");
    assert(ack["requestToken"]=="root");
    assert(ack["pageToken"]=="span-page-root:electronic:1");
    assert(ack["identity"].toObject()["dictionaryId"]=="electronic:1");
    auto *ackTabs=viewer.findChild<QTabBar*>();
    assert(ackTabs && ackTabs->count()==2);
    ackTabs->setCurrentIndex(1);
    assert(acks.size()==2); // ordinary currentChanged also acknowledges the applied root
    assert(acks[1].toObject()["pageToken"]=="span-page-root:electronic:2");

    viewer.hide();
    ready=false; observer.applied=false;
    auto noncanonical=electronicRoot(22,"electronic:01","span");
    noncanonical["dictionaries"]=QJsonArray{
        QJsonObject{{"id","electronic:01"},{"name","不正ID"},{"body","本文"}}};
    assert(viewer.message(noncanonical));
    ready=true; observer.applied=true; viewer.testNotifyFirstShowPlacement();
    assert(acks.size()==2); // noncanonical lookalikes do not receive type-22 ack

    viewer.hide();
    ready=false; observer.applied=false;
    assert(viewer.message(spanRoot(23)));
    ready=true; observer.applied=true; viewer.testNotifyFirstShowPlacement();
    assert(acks.size()==3);
    assert(acks[2].toObject()["pageToken"]=="span-page-root:span-only:0");

    viewer.hide();
    auto ordinary=display(24);
    auto ordinaryIdentity=ordinary["identity"].toObject();
    ordinaryIdentity["targetKind"]="candidate";
    ordinary["identity"]=ordinaryIdentity;
    assert(viewer.message(ordinary));
    wait(10);
    assert(acks.size()==3); // no root applied ack for ordinary candidate
}
