// Window lifetime of the actual viewer: identify it, give it a readable
// initial size, and survive a user-close without losing the helper.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <cassert>
#include <QComboBox>
#include <QTabBar>
#include <QTextBrowser>

class StackingObserver final : public QObject {
public:
    int changes=0;
    bool eventFilter(QObject *,QEvent *event) override {
        if(event->type()==QEvent::ZOrderChange) ++changes;
        return false;
    }
};

static QJsonObject display(int generation, bool twoDictionaries=false)
{
    QJsonArray dictionaries{QJsonObject{{"id","homonym"},{"name","用例"},{"body","本文"}}};
    if (twoDictionaries)
        dictionaries.append(QJsonObject{{"id","jiten"},{"name","辞典"},{"body","第二"}});
    return {{"version",1},{"action","display"},{"token",QString::number(generation)},
            {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
                {"compositionGeneration",generation},{"ordinal",1},{"dictionaryId","homonym"}}},
            {"format","plain"},{"kind","同音語用例"},{"heading","見出し"},{"dictionaries",dictionaries}};
}

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    Viewer viewer;
    assert(viewer.windowTitle().contains(QStringLiteral("ATOK")));
    assert(viewer.windowTitle().contains(QStringLiteral("同音語用例")));
    assert(viewer.minimumWidth()==180 && viewer.minimumHeight()==220);
    assert(viewer.width()==280 && viewer.height()==420); // half width, unchanged height
    assert(viewer.testAttribute(Qt::WA_ShowWithoutActivating));
    assert(viewer.windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus));
    assert(viewer.focusPolicy()==Qt::NoFocus);

    // Electronic dictionaries share the existing window as passive tabs,
    // never a focus-taking popup selector.
    auto *tabs=viewer.findChild<QTabBar*>();
    assert(tabs && "detail window must expose a tab bar");
    assert(tabs->focusPolicy()==Qt::NoFocus);
    assert(!tabs->usesScrollButtons());

    assert(!viewer.findChild<QComboBox*>());
    viewer.message(display(1)); assert(viewer.isVisible());
    assert(viewer.width()==280 && viewer.height()==420);
    bool headingSeen=false;
    for(auto *label:viewer.findChildren<QLabel*>()) {
        if(label->text()==QStringLiteral("見出し")) {
            headingSeen=true;
            assert(label->font().bold());
            assert(label->textFormat()==Qt::PlainText);
        }
        if(label->text()==QStringLiteral("同音語用例")) assert(!label->font().bold());
    }
    assert(headingSeen);
    assert(!tabs->isVisible()); // one dictionary: no selection needed
    const auto shownSize=viewer.size();
    StackingObserver stacking;
    viewer.installEventFilter(&stacking);
    viewer.message(display(2,true)); // two dictionaries keep the existing schema working
    assert(tabs->tabText(0)==QStringLiteral("用例"));
    assert(tabs->tabText(1)==QStringLiteral("辞典")); // shorten only when space is insufficient
    assert(viewer.isVisible() && tabs->isVisible() && tabs->count()==2);
    assert(stacking.changes==0); // updating a passive viewer must not request raising it

    // A window-manager close hides the window but must not end the helper.
    viewer.close();
    assert(!viewer.isVisible());
    assert(viewer.message(display(2,true))); // same generation: valid stale no-op
    assert(!viewer.isVisible());
    viewer.message(display(3,true));
    assert(viewer.isVisible());
    assert(viewer.size()==shownSize);
    assert(viewer.windowTitle().contains(QStringLiteral("ATOK")));
    auto longContent=display(4,true);
    longContent["heading"]=QString(900,QChar(u'長'));
    auto dictionaries=longContent["dictionaries"].toArray();
    auto firstDictionary=dictionaries[0].toObject();
    firstDictionary["name"]=QString(256,QChar(u'辞'));
    dictionaries[0]=firstDictionary;
    longContent["dictionaries"]=dictionaries;
    viewer.message(longContent);
    assert(viewer.isVisible() && viewer.width()==280); // Long text must wrap instead of enlarging the window.

    // The stdin hide action and the close button share the same reveal path.
    auto hide=QJsonObject{{"version",1},{"action","hide"},{"identity",display(5)["identity"]}};
    auto hideIdentity=hide["identity"].toObject(); hideIdentity["ordinal"]=0; hide["identity"]=hideIdentity;
    viewer.message(hide); assert(!viewer.isVisible());
    viewer.message(display(6,true)); assert(viewer.isVisible());
    return 0;
}
