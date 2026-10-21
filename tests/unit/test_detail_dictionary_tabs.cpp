// Parent acceptance contract: a narrow passive window fits every dictionary
// tab, and selects the identity requested by the sender rather than tab zero.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QTabBar>
#include <QTextBrowser>
#include <cassert>

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    Viewer viewer;
    QJsonArray entries;
    entries.append(QJsonObject{{"id","homonym"},{"name","用例"},{"body","plain <b>literal</b>"}});
    for(int i=0;i<10;++i)
        entries.append(QJsonObject{{"id",QString("dictionary-%1").arg(i)},
            {"name",QString("とても長い電子辞典の正式名称%1").arg(i)},
            {"body",QString("dictionary body %1").arg(i)}});
    auto message=QJsonObject{{"version",1},{"action","display"},{"token","tabs-test"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",1},{"ordinal",1},{"dictionaryId","dictionary-9"}}},
        {"format","plain"},{"kind","用例・電子辞典"},{"heading","候補"},
        {"dictionaries",entries}};
    assert(viewer.message(message));
    app.processEvents();
    auto *tabs=viewer.findChild<QTabBar*>();
    assert(tabs && "dictionary selector must be a tab bar, not a popup");
    assert(tabs->count()==11);
    assert(tabs->currentIndex()==10);
    assert(tabs->focusPolicy()==Qt::NoFocus && !tabs->usesScrollButtons());
    assert(viewer.width()==280 && viewer.height()==420);
    for(int width:{280,180}) {
        viewer.resize(width,420);
        app.processEvents();
        assert(viewer.width()==width);
        for(int i=0;i<tabs->count();++i) {
            const auto rect=tabs->tabRect(i);
            assert(rect.width()>0 && rect.left()>=0 && rect.right()<tabs->width());
            assert(!tabs->tabText(i).isEmpty());
            assert(!tabs->tabToolTip(i).isEmpty());
            tabs->setCurrentIndex(i);
            assert(tabs->currentIndex()==i);
            assert(!tabs->hasFocus());
        }
    }
    auto next=QJsonObject{{"version",1},{"action","next"},{"identity",message["identity"]}};
    assert(viewer.message(next));
    assert(tabs->currentIndex()==0); // last tab wraps to the first
    for(int i=1;i<=11;++i) {
        assert(viewer.message(next));
        assert(tabs->currentIndex()==i%11);
    }
    auto stale=next;
    auto identity=stale["identity"].toObject();
    identity["contextGeneration"]=2;
    stale["identity"]=identity;
    assert(viewer.message(stale)); // unrelated identity is a harmless no-op
    assert(tabs->currentIndex()==0);
    auto mixed=message;
    auto mixedEntries=entries;
    auto markup=mixedEntries[1].toObject();
    markup["format"]="atok"; markup["body"]="<b>dictionary markup</b>";
    mixedEntries[1]=markup; mixed["dictionaries"]=mixedEntries;
    mixed["identity"]=QJsonObject{{"session",1},{"contextGeneration",1},
        {"compositionGeneration",2},{"ordinal",1},{"dictionaryId","homonym"}};
    mixed["token"]="mixed";
    assert(viewer.message(mixed));
    auto *browser=viewer.findChild<QTextBrowser*>(); assert(browser);
    assert(browser->toPlainText()=="plain <b>literal</b>");
    tabs->setCurrentIndex(1);
    assert(browser->toPlainText().contains("dictionary markup"));
    assert(browser->toHtml().contains("font-weight"));
    return 0;
}
