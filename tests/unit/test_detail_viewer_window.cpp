// Window lifetime of the actual viewer: identify it, give it a readable
// initial size, and survive a user-close without losing the helper.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <cassert>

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
    assert(viewer.minimumWidth()>=320 && viewer.minimumHeight()>=160);
    assert(viewer.width()>=480 && viewer.height()>=320); // readable before the first show
    assert(viewer.testAttribute(Qt::WA_ShowWithoutActivating));
    assert(viewer.windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus));
    assert(viewer.focusPolicy()==Qt::NoFocus);

    auto *combo=viewer.findChild<QComboBox*>(); assert(combo);
    viewer.message(display(1)); assert(viewer.isVisible());
    assert(!combo->isVisible()); // one dictionary: no selection needed
    const auto shownSize=viewer.size();
    StackingObserver stacking;
    viewer.installEventFilter(&stacking);
    viewer.message(display(2,true)); // two dictionaries keep the existing schema working
    assert(viewer.isVisible() && combo->isVisible() && combo->count()==2);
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

    // The stdin hide action and the close button share the same reveal path.
    auto hide=QJsonObject{{"version",1},{"action","hide"},{"identity",display(4)["identity"]}};
    auto hideIdentity=hide["identity"].toObject(); hideIdentity["ordinal"]=0; hide["identity"]=hideIdentity;
    viewer.message(hide); assert(!viewer.isVisible());
    viewer.message(display(5,true)); assert(viewer.isVisible());
    return 0;
}
