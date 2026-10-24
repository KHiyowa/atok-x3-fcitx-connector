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
    Viewer viewer;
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
}
