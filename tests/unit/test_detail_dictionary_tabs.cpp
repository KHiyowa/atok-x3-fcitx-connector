// Parent acceptance contract: a narrow passive window fits every dictionary
// tab, and selects the identity requested by the sender rather than tab zero.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include "../../src/ipc/detail_limits.h"
#include <QTabBar>
#include <QTextBrowser>
#include <QMouseEvent>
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
    assert(viewer.windowTitle()==entries[10].toObject()["name"].toString());
    auto titleLabels=viewer.findChildren<QLabel*>();
    assert(titleLabels.size()==2);
    assert(titleLabels[1]->text()==entries[10].toObject()["name"].toString());
    assert(tabs->focusPolicy()==Qt::NoFocus && !tabs->usesScrollButtons());
    assert(viewer.width()==400 && viewer.height()==440);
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
            assert(viewer.windowTitle()==entries[i].toObject()["name"].toString());
            assert(titleLabels[1]->text()==entries[i].toObject()["name"].toString());
            assert(!tabs->hasFocus());
        }
    }
    auto next=QJsonObject{{"version",1},{"action","next"},{"identity",message["identity"]}};
    assert(viewer.message(next));
    assert(tabs->currentIndex()==0); // last tab wraps to the first
    assert(viewer.windowTitle()==QStringLiteral("用例"));
    for(int i=1;i<=11;++i) {
        assert(viewer.message(next));
        assert(tabs->currentIndex()==i%11);
        assert(viewer.windowTitle()==entries[i%11].toObject()["name"].toString());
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
    // The complete group up to the explicit connector bound is rendered.
    QJsonArray maxSections;
    for(int i=0;i<ATOK_HOMONYM_MAX;++i)
        maxSections.append(QJsonObject{{"heading",QString("Group section %1").arg(i+1)},
            {"body",QString("Group body %1").arg(i+1)}});
    auto maxGroup=grouped;auto maxEntries=groupedEntries;auto maxHomonym=maxEntries[0].toObject();
    maxHomonym["sections"]=maxSections;maxEntries[0]=maxHomonym;maxGroup["dictionaries"]=maxEntries;
    maxGroup["identity"]=QJsonObject{{"session",1},{"contextGeneration",1},
        {"compositionGeneration",4},{"ordinal",1},{"dictionaryId","homonym"}};
    maxGroup["token"]="max-sections";
    Viewer maxViewer;assert(maxViewer.message(maxGroup));
    auto *maxBrowser=maxViewer.findChild<QTextBrowser*>();assert(maxBrowser);
    assert(maxBrowser->toPlainText().contains(QString("Group section %1").arg(ATOK_HOMONYM_MAX)));
    assert(maxBrowser->toPlainText().contains(QString("Group body %1").arg(ATOK_HOMONYM_MAX)));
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
    for(int i=0;i<=ATOK_HOMONYM_MAX;++i)tooMany.append(QJsonObject{{"heading","word"},{"body","text"}});
    rejectsSections(tooMany);
    for(int i=0;i<9;++i)tooLarge.append(QJsonObject{{"heading","word"},{"body",QString(32768,'B')}});
    rejectsSections(tooLarge);
    // User clicks, not rendering, may launch validated external dictionary
    // links. Keep all original-resource loading and arbitrary schemes denied.
    std::vector<QUrl> opened;
    Viewer clickable([&](const QUrl &url){opened.push_back(url);return true;});
    auto linked=message;
    linked["identity"]=QJsonObject{{"session",1},{"contextGeneration",1},
        {"compositionGeneration",1},{"ordinal",1},{"dictionaryId","links"}};
    linked["dictionaries"]=QJsonArray{QJsonObject{{"id","links"},{"name","Link dictionary"},
        {"format","atok"},{"body","<URL href=\"https://example.invalid/map?q=x&amp;y=z\">Open example</URL>"}}};
    assert(clickable.message(linked)&&opened.empty());
    auto *linkBrowser=clickable.findChild<QTextBrowser*>();assert(linkBrowser);
    assert(linkBrowser->textInteractionFlags().testFlag(Qt::LinksAccessibleByMouse));
    assert(!linkBrowser->openLinks()&&!linkBrowser->openExternalLinks());
    auto linkCursor=linkBrowser->document()->find(QStringLiteral("Open example"));
    assert(!linkCursor.isNull()&&linkCursor.charFormat().isAnchor());
    const auto handle=QUrl(linkCursor.charFormat().anchorHref());
    assert(handle.scheme()==QStringLiteral("atok-link"));
    auto activate=[&](const QUrl &url) {
        assert(QMetaObject::invokeMethod(linkBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,url)));
    };
    activate(handle);
    assert(opened.size()==1&&opened[0]==QUrl("https://example.invalid/map?q=x&y=z"));
    for(const auto &bad:{"https://example.invalid/", "file:///etc/passwd", "javascript:bad()",
                         "atok-link:0", "atok-link:999999", "atok-link:../1"}) activate(QUrl(bad));
    assert(opened.size()==1);
    auto linkedHide=QJsonObject{{"version",1},{"action","hide"},{"identity",linked["identity"]}};
    auto hiddenIdentity=linkedHide["identity"].toObject();hiddenIdentity["ordinal"]=0;
    linkedHide["identity"]=hiddenIdentity;
    assert(clickable.message(linkedHide));activate(handle);assert(opened.size()==1);
    auto manyLinks=linked;
    auto manyIdentity=linked["identity"].toObject();manyIdentity["compositionGeneration"]=2;
    manyLinks["identity"]=manyIdentity;
    QString manyBody;
    for(int i=1;i<=12;++i)manyBody+=QString("<URL href=\"https://example.invalid/%1\">Link %1!</URL> ").arg(i);
    manyLinks["dictionaries"]=QJsonArray{
        QJsonObject{{"id","links"},{"name","First"},{"format","atok"},{"body",manyBody}},
        QJsonObject{{"id","other"},{"name","Second"},{"format","atok"},
                    {"body","<URL href=\"https://example.invalid/other\">Other link</URL>"}}};
    assert(clickable.message(manyLinks));activate(handle);assert(opened.size()==1);
    for(int i:{1,10,11,12}) {
        auto cursor=linkBrowser->document()->find(QString("Link %1!").arg(i));assert(!cursor.isNull());
        activate(QUrl(cursor.charFormat().anchorHref()));
        assert(opened.back()==QUrl(QString("https://example.invalid/%1").arg(i)));
    }
    assert(opened.size()==5);
    auto *linkTabs=clickable.findChild<QTabBar*>();assert(linkTabs);
    linkTabs->setCurrentIndex(1);
    auto otherCursor=linkBrowser->document()->find(QStringLiteral("Other link"));assert(!otherCursor.isNull());
    auto inactiveHandle=QUrl(otherCursor.charFormat().anchorHref());linkTabs->setCurrentIndex(0);
    activate(inactiveHandle);assert(opened.size()==5);
    auto unsafe=linked;auto unsafeIdentity=linked["identity"].toObject();unsafeIdentity["compositionGeneration"]=3;
    unsafe["identity"]=unsafeIdentity;
    unsafe["dictionaries"]=QJsonArray{QJsonObject{{"id","links"},{"name","Unsafe"},{"format","atok"},
        {"body","<URL href=\"https://example.invalid/%0Acommand\">Encoded control</URL> "
                 "<URL href=\"https://example.invalid/%5Cpath\">Encoded backslash</URL>"}}};
    assert(clickable.message(unsafe));
    for(const auto &label:{QStringLiteral("Encoded control"),QStringLiteral("Encoded backslash")}) {
        auto cursor=linkBrowser->document()->find(label);assert(!cursor.isNull());
        if(cursor.charFormat().isAnchor())activate(QUrl(cursor.charFormat().anchorHref()));
    }
    assert(opened.size()==5);
    // Exercise the actual QTextBrowser mouse path as well as dispatch signals.
    std::vector<QUrl> mouseOpened;
    Viewer mouseViewer([&](const QUrl &url){mouseOpened.push_back(url);return true;});
    assert(mouseViewer.message(linked));app.processEvents();
    auto *mouseBrowser=mouseViewer.findChild<QTextBrowser*>();assert(mouseBrowser);
    auto mouseCursor=mouseBrowser->document()->find(QStringLiteral("Open example"));assert(!mouseCursor.isNull());
    mouseCursor.setPosition(mouseCursor.selectionStart()+1);
    const auto cursorRect=mouseBrowser->cursorRect(mouseCursor);
    const QPointF local=cursorRect.topLeft()+QPoint(1,cursorRect.height()/2);
    const QPointF global=mouseBrowser->viewport()->mapToGlobal(local.toPoint());
    QMouseEvent press(QEvent::MouseButtonPress,local,local,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease,local,local,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(mouseBrowser->viewport(),&press);
    QApplication::sendEvent(mouseBrowser->viewport(),&release);
    app.processEvents();
    assert(mouseOpened.size()==1&&mouseOpened[0]==QUrl("https://example.invalid/map?q=x&y=z"));
    assert(!mouseBrowser->hasFocus());
    // Internal A anchors (including variants inside KWIC) travel over the
    // authenticated helper channel, never through the external URL opener.
    std::vector<QJsonObject> navigations;
    Viewer internal([&](const QUrl &){assert(false);return false;},
        [&](const QJsonObject &action){navigations.push_back(action);return true;});
    auto internalMessage=linked;
    internalMessage["dictionaries"]=QJsonArray{QJsonObject{{"id","links"},{"name","Kanji"},
        {"format","atok"},{"body","<EXT02><KWIC><A href=\"齋\">Variant</A></KWIC></EXT02>"}}};
    assert(internal.message(internalMessage)&&navigations.empty());
    auto *internalBrowser=internal.findChild<QTextBrowser*>();assert(internalBrowser);
    auto internalCursor=internalBrowser->document()->find(QStringLiteral("Variant"));assert(!internalCursor.isNull());
    auto internalHandle=QUrl(internalCursor.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(internalBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,internalHandle)));
    assert(navigations.size()==1);
    auto action=navigations.back();
    assert(action["version"].toInt()==1&&action["action"].toString()==QStringLiteral("navigate"));
    assert(action["token"]==internalMessage["token"]&&action["word"].toString()==QStringLiteral("齋"));
    assert(action["identity"]==internalMessage["identity"]);
    assert(!action["requestToken"].toString().isEmpty());
    // The result changes only the resolved dictionary; it does not rebuild
    // literal homonym sections, widen the window, or change candidate identity.
    auto navigationResult=QJsonObject{{"version",1},{"action","navigation"},
        {"token",action["token"]},{"requestToken",action["requestToken"]},
        {"identity",action["identity"]},{"word",action["word"]},{"miss",false},
        {"dictionary",QJsonObject{{"id","resolved"},{"name","Resolved dictionary"},
            {"format","atok"},{"body","<KWIC>Resolved variant</KWIC><A href=\"合成線　\">Next reference</A>"}}}};
    auto unrelatedResult=navigationResult;unrelatedResult["requestToken"]="obsolete-request";
    assert(internal.message(unrelatedResult));
    assert(internalBrowser->toPlainText().contains(QStringLiteral("Variant")));
    assert(!internalBrowser->toPlainText().contains(QStringLiteral("Resolved variant")));
    assert(internal.message(navigationResult));
    assert(internalBrowser->toPlainText().contains(QStringLiteral("Resolved variant")));
    assert(internal.windowTitle()==QStringLiteral("Resolved dictionary"));
    assert(internal.width()==400&&internal.height()==440&&!internalBrowser->hasFocus());
    assert(QMetaObject::invokeMethod(internalBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,internalHandle)));
    assert(navigations.size()==1); // old record's handle cannot trigger a new traversal
    internalCursor=internalBrowser->document()->find(QStringLiteral("Next reference"));
    internalHandle=QUrl(internalCursor.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(internalBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,internalHandle)));
    assert(navigations.size()==2&&navigations.back()["word"].toString()==QStringLiteral("合成線　"));
    assert(navigations.back()["identity"].toObject()["dictionaryId"].toString()==QStringLiteral("resolved"));
    auto secondResult=navigationResult;secondResult["identity"]=navigations.back()["identity"];
    secondResult["requestToken"]=navigations.back()["requestToken"];secondResult["word"]=navigations.back()["word"];
    secondResult["dictionary"]=QJsonObject{{"id","resolved"},{"name","Resolved dictionary"},
        {"format","atok"},{"body","<KWIC>Second record</KWIC><A href=\"合成先\">Third reference</A>"}};
    assert(internal.message(secondResult));
    assert(internalBrowser->toPlainText().contains(QStringLiteral("Second record")));
    assert(QMetaObject::invokeMethod(internalBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,internalHandle)));
    assert(navigations.size()==2); // replaced record, same tab and sender generation
    auto *internalTabs=internal.findChild<QTabBar*>();assert(internalTabs&&internalTabs->count()==2);
    internalTabs->setCurrentIndex(0);
    internalCursor=internalBrowser->document()->find(QStringLiteral("Variant"));assert(!internalCursor.isNull());
    internalHandle=QUrl(internalCursor.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(internalBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,internalHandle)));
    assert(navigations.size()==3&&navigations.back()["word"].toString()==QStringLiteral("齋"));
    auto missResult=navigationResult;missResult["identity"]=navigations.back()["identity"];
    missResult["requestToken"]=navigations.back()["requestToken"];missResult["word"]=navigations.back()["word"];
    missResult["miss"]=true;
    missResult["dictionary"]=QJsonObject{{"id",""},{"name",""},{"format","atok"},{"body",""}};
    assert(internal.message(missResult)&&internal.isVisible());
    assert(internalBrowser->toPlainText().contains(QStringLiteral("Variant")));
    bool missVisible=false;
    for(auto *label:internal.findChildren<QLabel*>())
        missVisible|=label->isVisible()&&label->text().contains(QStringLiteral("該当"));
    assert(missVisible&&internal.windowTitle()==QStringLiteral("Kanji"));
    auto internalHide=linkedHide;assert(internal.message(internalHide));
    assert(internal.message(navigationResult)&&!internal.isVisible()); // stale success cannot reopen
    // English multi-word references retain literal spaces through the viewer
    // action, and must never be dispatched to the external URL opener.
    std::vector<QJsonObject> phraseActions;
    Viewer phrases([&](const QUrl &){assert(false);return false;},
        [&](const QJsonObject &request){phraseActions.push_back(request);return true;});
    auto phraseMessage=linked;
    phraseMessage["dictionaries"]=QJsonArray{QJsonObject{{"id","links"},{"name","Synthetic English dictionary"},
        {"format","atok"},{"body","<A href=\"synthetic phrase \">Phrase reference</A>"}}};
    assert(phrases.message(phraseMessage));
    auto *phraseBrowser=phrases.findChild<QTextBrowser*>();assert(phraseBrowser);
    assert(!phraseBrowser->toPlainText().contains("unsupported:"));
    auto phraseCursor=phraseBrowser->document()->find("Phrase reference");assert(!phraseCursor.isNull());
    assert(QMetaObject::invokeMethod(phraseBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(phraseCursor.charFormat().anchorHref()))));
    assert(phraseActions.size()==1);
    assert(phraseActions[0]["word"].toString()==QStringLiteral("synthetic phrase "));
    assert(phraseActions[0]["identity"]==phraseMessage["identity"]);
    return 0;
}
