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
    // One homonym tab contains the whole LE group, not one tab per word.
    auto grouped=mixed;auto groupedEntries=mixedEntries;
    auto homonym=groupedEntries[0].toObject();
    homonym["body"]="legacy selected body";
    homonym["sections"]=QJsonArray{
        QJsonObject{{"heading","First <b>literal</b>"},{"body","First explanation"}},
        QJsonObject{{"heading","Second"},{"body","Second <img src='file:///etc/passwd'> explanation"}},
        QJsonObject{{"heading","Third"},{"body","Third explanation"}}};
    groupedEntries[0]=homonym;grouped["dictionaries"]=groupedEntries;
    grouped["identity"]=QJsonObject{{"session",1},{"contextGeneration",1},
        {"compositionGeneration",3},{"ordinal",1},{"dictionaryId","homonym"}};
    grouped["token"]="grouped";
    assert(viewer.message(grouped));assert(tabs->count()==11&&tabs->currentIndex()==0);
    auto plain=browser->toPlainText();
    assert(plain.indexOf("First <b>literal</b>")>=0);
    assert(plain.indexOf("First explanation")<plain.indexOf("Second"));
    assert(plain.indexOf("Second")<plain.indexOf("Third"));
    assert(plain.contains("<img src='file:///etc/passwd'>"));
    for(const auto &heading:{QString("First <b>literal</b>"),QString("Second"),QString("Third")}) {
        auto cursor=browser->document()->find(heading);assert(!cursor.isNull());
        assert(cursor.charFormat().fontWeight()>=QFont::Bold);
    }
    assert(browser->toHtml().contains("<hr"));
    auto groupedNext=QJsonObject{{"version",1},{"action","next"},{"identity",grouped["identity"]}};
    assert(viewer.message(groupedNext)&&tabs->currentIndex()==1);
    for(int i=0;i<10;++i)assert(viewer.message(groupedNext));
    assert(tabs->currentIndex()==0&&browser->toPlainText()==plain);
    auto rejectsSections=[&](const QJsonValue &sections,const QString &format="plain",const QString &id="homonym") {
        auto bad=grouped;auto list=groupedEntries;auto entry=list[0].toObject();
        entry["sections"]=sections;entry["format"]=format;entry["id"]=id;list[0]=entry;
        bad["dictionaries"]=list;Viewer invalid;assert(!invalid.message(bad));
    };
    rejectsSections(QJsonArray{});
    rejectsSections(QJsonObject{});
    rejectsSections(QJsonArray{QJsonValue(17)});
    rejectsSections(QJsonArray{QJsonObject{{"heading","missing body"}}});
    rejectsSections(QJsonArray{QJsonObject{{"heading",""},{"body","text"}}});
    rejectsSections(QJsonArray{QJsonObject{{"heading","word"},{"body",""}}});
    const auto validSections=homonym["sections"];
    rejectsSections(validSections,"atok");
    rejectsSections(validSections,"plain","not-homonym");
    rejectsSections(QJsonArray{QJsonObject{{"heading",QString(1025,'H')},{"body","text"}}});
    rejectsSections(QJsonArray{QJsonObject{{"heading","word"},{"body",QString(32769,'B')}}});
    QJsonArray tooMany,tooLarge;
    for(int i=0;i<10;++i)tooMany.append(QJsonObject{{"heading","word"},{"body","text"}});
    rejectsSections(tooMany);
    for(int i=0;i<9;++i)tooLarge.append(QJsonObject{{"heading","word"},{"body",QString(32768,'B')}});
    rejectsSections(tooLarge);
    return 0;
}
