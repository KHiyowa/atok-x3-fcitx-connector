#define main explain_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QTextBrowser>
#include <cassert>

static QJsonObject display(std::uint64_t generation,const QJsonArray &lines) {
    return QJsonObject{{"version",1},{"action","display"},{"token",QString::number(generation)},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",static_cast<double>(generation)},{"ordinal",0},
            {"dictionaryId","explain"},{"targetKind","explain"}}},
        {"format","explain"},{"kind","校正解説"},{"heading","校正解説"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","explain"},{"name","校正解説"},
            {"format","explain"},{"body","title\nbody\nexample\nnote"},{"lines",lines}}}}};
}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    Viewer viewer;
    const QJsonArray lines{
        QJsonObject{{"type",2},{"text","題名"},{"spans","00"}},
        QJsonObject{{"type",0},{"text","拝読いただきたい"},{"spans","00111100"}},
        QJsonObject{{"type",3},{"text","例示"},{"spans","00"}},
        QJsonObject{{"type",4},{"text","注記"},{"spans","00"}}};
    assert(viewer.message(display(1,lines)));
    app.processEvents();
    auto *browser=viewer.findChild<QTextBrowser*>(); assert(browser);
    assert(browser->toPlainText().contains(QStringLiteral("拝読いただきたい")));
    assert(browser->toHtml().contains(QStringLiteral("text-decoration: underline")));
    assert(viewer.windowTitle()==QStringLiteral("校正解説"));
    auto tabs=viewer.findChild<QTabBar*>(); assert(tabs && tabs->count()==1 && !tabs->isVisible());
    auto hide=QJsonObject{{"version",1},{"action","hide"},{"identity",QJsonObject{
        {"session",1},{"contextGeneration",1},{"compositionGeneration",2},
        {"ordinal",0},{"dictionaryId","explain"},{"targetKind","explain"}}}};
    assert(viewer.message(hide) && !viewer.isVisible());
    assert(viewer.message(display(2,lines)) && !viewer.isVisible()); // tombstoned generation cannot reopen
    assert(viewer.message(display(3,lines)));
    auto badLines=lines; auto bad=badLines[1].toObject(); bad["spans"]="1"; badLines[1]=bad;
    assert(!viewer.message(display(4,badLines)));
    assert(!viewer.isVisible());
    return 0;
}
