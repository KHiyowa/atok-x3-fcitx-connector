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
    const std::vector<QString> reorderedViewerIds{
        QStringLiteral("explain"),QStringLiteral("span-only:0"),QStringLiteral("span-only:1")};
    const std::vector<QString> sourceDetailIds{
        QStringLiteral("span-only:0"),QStringLiteral("span-only:1")};
    assert(detailGroupIndexForViewerSlot(2,reorderedViewerIds,sourceDetailIds)==1);
    const std::vector<QString> duplicateViewerIds{
        QStringLiteral("electronic:0"),QStringLiteral("electronic:0"),QStringLiteral("explain")};
    const std::vector<QString> duplicateDetailIds{
        QStringLiteral("electronic:0"),QStringLiteral("electronic:0")};
    assert(detailGroupIndexForViewerSlot(1,duplicateViewerIds,duplicateDetailIds)==1);
    assert(detailGroupIndexForViewerSlot(0,reorderedViewerIds,sourceDetailIds)==-1);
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
    auto internalHide=linkedHide;assert(internal.message(internalHide));
    assert(internal.message(navigationResult)&&!internal.isVisible()); // stale success cannot reopen
    // Candidate navigation selects and updates the resolved provider's
    // existing tab, without consuming the clicked source tab.
    std::vector<QJsonObject> ordinaryActions;
    Viewer ordinary({},[&](const QJsonObject &request) {
        ordinaryActions.push_back(request); return true;
    });
    auto ordinaryDisplay=linked;
    ordinaryDisplay["identity"]=QJsonObject{{"session",3},{"contextGeneration",4},
        {"compositionGeneration",5},{"ordinal",2},{"dictionaryId","homonym"}};
    ordinaryDisplay["dictionaries"]=QJsonArray{
        QJsonObject{{"id","homonym"},{"name","Candidate"},{"body","candidate context"}},
        QJsonObject{{"id","source-a"},{"name","Source A"},{"format","atok"},
            {"body","<A href=\"first-target\">First source link</A>"}},
        QJsonObject{{"id","resolved-id"},{"name","Source B"},{"format","atok"},
            {"body","<A href=\"untouched-target\">Untouched source link</A>"}}};
    assert(ordinary.message(ordinaryDisplay));
    auto *ordinaryTabs=ordinary.findChild<QTabBar*>();assert(ordinaryTabs&&ordinaryTabs->count()==3);
    auto *ordinaryBrowser=ordinary.findChild<QTextBrowser*>();assert(ordinaryBrowser);
    ordinaryTabs->setCurrentIndex(1);
    auto ordinaryFirst=ordinaryBrowser->document()->find(QStringLiteral("First source link"));
    assert(!ordinaryFirst.isNull());
    const auto ordinaryFirstHandle=QUrl(ordinaryFirst.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(ordinaryBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,ordinaryFirstHandle)));
    const auto ordinaryAction=ordinaryActions.back();
    auto ordinaryResult=QJsonObject{{"version",1},{"action","navigation"},
        {"token",ordinaryAction["token"]},{"requestToken",ordinaryAction["requestToken"]},
        {"identity",ordinaryAction["identity"]},{"word",ordinaryAction["word"]},{"miss",false},
        {"dictionary",QJsonObject{{"id","resolved-id"},{"name","Resolved source"},
            {"format","atok"},{"body","<A href=\"next-target\">Retained source link</A>"}}}};
    assert(ordinary.message(ordinaryResult));
    assert(ordinaryTabs->count()==3&&ordinaryTabs->currentIndex()==2);
    assert(ordinaryTabs->tabText(1)==QStringLiteral("Source A"));
    assert(ordinaryTabs->tabText(2)==QStringLiteral("Resolved source"));
    ordinaryTabs->setCurrentIndex(1);
    assert(ordinaryBrowser->toPlainText().contains(QStringLiteral("First source link")));
    ordinaryTabs->setCurrentIndex(2);
    assert(ordinaryBrowser->toPlainText().contains(QStringLiteral("Retained source link")));
    ordinaryTabs->setCurrentIndex(2);
    auto retainedCursor=ordinaryBrowser->document()->find(QStringLiteral("Retained source link"));
    assert(!retainedCursor.isNull());
    assert(QMetaObject::invokeMethod(ordinaryBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(retainedCursor.charFormat().anchorHref()))));
    assert(ordinaryActions.back()["identity"].toObject()["dictionaryId"]=="resolved-id");
    const auto retryAction=ordinaryActions.back();
    auto ordinaryMiss=QJsonObject{{"version",1},{"action","navigation"},
        {"token",retryAction["token"]},{"requestToken",retryAction["requestToken"]},
        {"identity",retryAction["identity"]},{"word",retryAction["word"]},{"miss",true},
        {"dictionary",QJsonObject{{"id",""},{"name",""},{"format","atok"},{"body",""}}}};
    assert(ordinary.message(ordinaryMiss));
    assert(ordinaryTabs->currentIndex()==2&&ordinaryTabs->tabText(1)=="Source A"&&
        ordinaryBrowser->toPlainText().contains(QStringLiteral("Retained source link")));
    // A result with a provider ID not yet represented by a tab is appended,
    // and subsequent anchor requests use that provider identity.
    ordinaryTabs->setCurrentIndex(1);
    ordinaryFirst=ordinaryBrowser->document()->find(QStringLiteral("First source link"));
    assert(!ordinaryFirst.isNull());
    assert(QMetaObject::invokeMethod(ordinaryBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(ordinaryFirst.charFormat().anchorHref()))));
    const auto newProviderAction=ordinaryActions.back();
    auto newProviderResult=QJsonObject{{"version",1},{"action","navigation"},
        {"token",newProviderAction["token"]},{"requestToken",newProviderAction["requestToken"]},
        {"identity",newProviderAction["identity"]},{"word",newProviderAction["word"]},{"miss",false},
        {"dictionary",QJsonObject{{"id","new-provider"},{"name","New provider"},
            {"format","atok"},{"body","<A href=\"final-target\">New provider link</A>"}}}};
    assert(ordinary.message(newProviderResult));
    assert(ordinaryTabs->count()==4&&ordinaryTabs->currentIndex()==3);
    assert(ordinaryTabs->tabText(1)=="Source A"&&ordinaryTabs->tabText(3)=="New provider");
    auto newProviderCursor=ordinaryBrowser->document()->find(QStringLiteral("New provider link"));
    assert(!newProviderCursor.isNull());
    assert(QMetaObject::invokeMethod(ordinaryBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(newProviderCursor.charFormat().anchorHref()))));
    assert(ordinaryActions.back()["identity"].toObject()["dictionaryId"]=="new-provider");
    // Current-span pages require an explicit receipt only after the complete
    // display/navigation result has been applied to a visible tab.
    std::vector<QJsonObject> spanReverse;
    Viewer spanViewer({},[&](const QJsonObject &request){spanReverse.push_back(request);return true;});
    const QJsonObject spanIdentity{{"session",7},{"contextGeneration",3},
        {"compositionGeneration",12},{"ordinal",0},{"dictionaryId","span-only:0"},
        {"targetKind","span"}};
    QJsonObject spanDisplay{{"version",1},{"action","display"},{"scope","detail"},
        {"token","12"},{"identity",spanIdentity},{"applyAck",true},
        {"pageToken","span-page-7-3-12"},{"revision",12},{"format","atok"},
        {"kind","Current span"},{"heading","root"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","span-only:0"},{"name","Root"},
            {"format","atok"},{"body","<A href=\"first\">First link</A>"}},
            QJsonObject{{"id","span-only:1"},{"name","Other source"},
            {"format","atok"},{"body","<A href=\"other\">Other link</A>"}}}}};
    auto malformedSpanDisplay=spanDisplay;
    malformedSpanDisplay.remove("revision");
    Viewer malformedSpan;
    assert(!malformedSpan.message(malformedSpanDisplay));
    malformedSpan.close();
    assert(spanViewer.message(spanDisplay)&&spanViewer.isVisible());
    assert(spanReverse.size()==1&&spanReverse.back()["action"]=="navigation-applied"&&
        spanReverse.back()["requestToken"]=="root"&&
        spanReverse.back()["pageToken"]=="span-page-7-3-12:span-only:0"&&
        spanReverse.back()["identity"].toObject()["dictionaryId"]=="span-only:0");
    auto *spanTabs=spanViewer.findChild<QTabBar*>();assert(spanTabs&&spanTabs->count()==2);
    spanTabs->setCurrentIndex(1);
    assert(spanReverse.size()==2&&spanReverse.back()["action"]=="navigation-applied"&&
        spanReverse.back()["pageToken"]=="span-page-7-3-12:span-only:1"&&
        spanReverse.back()["identity"].toObject()["dictionaryId"]=="span-only:1");
    auto *spanBrowser=spanViewer.findChild<QTextBrowser*>();assert(spanBrowser);
    auto spanOtherCursor=spanBrowser->document()->find(QStringLiteral("Other link"));assert(!spanOtherCursor.isNull());
    auto otherHandle=QUrl(spanOtherCursor.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(spanBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,otherHandle)));
    assert(spanReverse.size()==3&&spanReverse.back()["action"]=="navigate"&&
        spanReverse.back()["pageToken"]=="span-page-7-3-12:span-only:1"&&
        spanReverse.back()["identity"].toObject()["dictionaryId"]=="span-only:1");
    const auto otherAction=spanReverse.back();
    auto otherCancel=QJsonObject{{"version",1},{"action","navigation"},{"token",otherAction["token"]},
        {"requestToken",otherAction["requestToken"]},{"identity",otherAction["identity"]},
        {"word",otherAction["word"]},{"miss",false},{"cancel",true}};
    assert(spanViewer.message(otherCancel));
    spanTabs->setCurrentIndex(0);
    assert(spanReverse.size()==4&&spanReverse.back()["pageToken"]=="span-page-7-3-12:span-only:0");
    auto spanCursor=spanBrowser->document()->find(QStringLiteral("First link"));assert(!spanCursor.isNull());
    auto spanHandle=QUrl(spanCursor.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(spanBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,spanHandle)));
    assert(spanReverse.size()==5&&spanReverse.back()["action"]=="navigate"&&
        spanReverse.back()["pageToken"]=="span-page-7-3-12:span-only:0"&&spanReverse.back()["revision"]==12);
    const auto spanAction=spanReverse.back();
    QJsonObject spanResult{{"version",1},{"action","navigation"},{"token",spanAction["token"]},
        {"requestToken",spanAction["requestToken"]},{"identity",spanAction["identity"]},
        {"word",spanAction["word"]},{"miss",false},{"pageToken","span-result-7-1-29"},
        {"revision",29},{"applyAck",true},
        {"dictionary",QJsonObject{{"id","electronic:0"},{"name","Linked"},
            {"format","atok"},{"body","<A href=\"second\">Second link</A>"}}}};
    auto badSpanResult=spanResult;badSpanResult.remove("applyAck");
    assert(spanViewer.message(badSpanResult));
    assert(spanBrowser->toPlainText().contains(QStringLiteral("First link")));
    assert(spanViewer.message(spanResult));
    assert(spanReverse.size()==6&&spanReverse.back()["action"]=="navigation-applied"&&
        spanReverse.back()["pageToken"]=="span-result-7-1-29"&&spanReverse.back()["revision"]==29&&
        spanReverse.back()["word"]==spanAction["word"]);
    assert(spanTabs->count()==2&&spanTabs->tabText(0)==QStringLiteral("Linked")&&
        spanTabs->tabText(1)==QStringLiteral("Other source")&&spanTabs->currentIndex()==0);
    auto secondCursor=spanBrowser->document()->find(QStringLiteral("Second link"));assert(!secondCursor.isNull());
    auto secondHandle=QUrl(secondCursor.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(spanBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,secondHandle)));
    assert(spanReverse.size()==7&&spanReverse.back()["action"]=="navigate"&&
        spanReverse.back()["pageToken"]=="span-result-7-1-29"&&spanReverse.back()["revision"]==29);
    spanViewer.close();
    // Updating a non-primary span source must replace that exact source slot,
    // even when q27 resolves to an electronic ID already used by another tab.
    std::vector<QJsonObject> collisionReverse;
    Viewer collisionViewer({},[&](const QJsonObject &request){collisionReverse.push_back(request);return true;});
    auto collisionDisplay=spanDisplay;
    collisionDisplay["token"]="31";
    auto collisionIdentity=spanIdentity;
    collisionIdentity["compositionGeneration"]=31;
    collisionDisplay["identity"]=collisionIdentity;
    collisionDisplay["pageToken"]="span-page-7-3-31";
    collisionDisplay["revision"]=31;
    assert(collisionViewer.message(collisionDisplay));
    auto *collisionTabs=collisionViewer.findChild<QTabBar*>();assert(collisionTabs&&collisionTabs->count()==2);
    auto *collisionBrowser=collisionViewer.findChild<QTextBrowser*>();assert(collisionBrowser);
    auto clickText=[&](const QString &label) {
        const auto cursor=collisionBrowser->document()->find(label);
        assert(!cursor.isNull());
        assert(QMetaObject::invokeMethod(collisionBrowser,"anchorClicked",Qt::DirectConnection,
            Q_ARG(QUrl,QUrl(cursor.charFormat().anchorHref()))));
    };
    clickText(QStringLiteral("First link"));
    auto firstCollisionAction=collisionReverse.back();
    auto firstCollisionResult=QJsonObject{{"version",1},{"action","navigation"},
        {"token",firstCollisionAction["token"]},{"requestToken",firstCollisionAction["requestToken"]},
        {"identity",firstCollisionAction["identity"]},{"word",firstCollisionAction["word"]},
        {"miss",false},{"pageToken","span-result-7-0-32"},{"revision",32},{"applyAck",true},
        {"dictionary",QJsonObject{{"id","electronic:0"},{"name","First result"},
            {"format","atok"},{"body","<A href=\"first-next\">First branch</A>"}}}};
    assert(collisionViewer.message(firstCollisionResult)&&collisionTabs->count()==2);
    assert(collisionReverse.back()["action"]=="navigation-applied"&&
        collisionReverse.back()["pageToken"]=="span-result-7-0-32"&&
        collisionReverse.back()["identity"].toObject()["dictionaryId"]=="electronic:0"&&
        collisionReverse.back()["word"]==firstCollisionAction["word"]);
    collisionTabs->setCurrentIndex(1);
    assert(collisionBrowser->toPlainText().contains(QStringLiteral("Other link")));
    assert(collisionReverse.back()["action"]=="navigation-applied"&&
        collisionReverse.back()["pageToken"]=="span-page-7-3-31:span-only:1"&&
        collisionReverse.back()["identity"].toObject()["dictionaryId"]=="span-only:1"&&
        collisionReverse.back()["word"].toString().isEmpty());
    clickText(QStringLiteral("Other link"));
    const auto secondCollisionAction=collisionReverse.back();
    // Deliberately collide with the already-present electronic:0 identity.
    auto secondCollisionResult=QJsonObject{{"version",1},{"action","navigation"},
        {"token",secondCollisionAction["token"]},{"requestToken",secondCollisionAction["requestToken"]},
        {"identity",secondCollisionAction["identity"]},{"word",secondCollisionAction["word"]},
        {"miss",false},{"pageToken","span-result-7-1-33"},{"revision",33},{"applyAck",true},
        {"dictionary",QJsonObject{{"id","electronic:0"},{"name","Second result"},
            {"format","atok"},{"body","<A href=\"second-next\">Second branch</A>"}}}};
    assert(collisionViewer.message(secondCollisionResult));
    assert(collisionReverse.back()["action"]=="navigation-applied"&&
        collisionReverse.back()["pageToken"]=="span-result-7-1-33"&&
        collisionReverse.back()["identity"].toObject()["dictionaryId"]=="electronic:0"&&
        collisionReverse.back()["word"]==secondCollisionAction["word"]);
    assert(collisionTabs->count()==2&&collisionTabs->currentIndex()==1&&
        collisionTabs->tabText(0)==QStringLiteral("First result")&&
        collisionTabs->tabText(1)==QStringLiteral("Second result")&&
        collisionBrowser->toPlainText().contains(QStringLiteral("Second branch")));
    // A scoped explanation refresh prepends its own tab and rebuilds the
    // combined list. Duplicate dictionary IDs must not move the selection
    // from the second detail slot to the first matching ID.
    const QJsonObject collisionExplainIdentity{{"session",7},{"contextGeneration",3},
        {"compositionGeneration",34},{"ordinal",0},{"dictionaryId","explain"},
        {"targetKind","explain"}};
    const QJsonObject collisionExplain{{"version",1},{"action","display"},{"scope","explain"},
        {"token","explain-34"},{"identity",collisionExplainIdentity},{"format","explain"},
        {"kind","Correction explanation"},{"heading","Explanation"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","explain"},{"name","Explanation"},
            {"format","explain"},{"body","title\nbody\nexample\nnote"},
            {"lines",QJsonArray{
                QJsonObject{{"type",2},{"text","Ti"},{"spans","00"}},
                QJsonObject{{"type",0},{"text","Explanation body"},{"spans","0000000000000000"}},
                QJsonObject{{"type",3},{"text","Ex"},{"spans","00"}},
                QJsonObject{{"type",4},{"text","Nt"},{"spans","00"}}}}}}}};
    assert(collisionTabs->currentIndex()==1);
    assert(collisionViewer.message(collisionExplain));
    assert(collisionTabs->count()==3&&collisionTabs->currentIndex()==2&&
        collisionBrowser->toPlainText().contains(QStringLiteral("Second branch")));
    const auto collisionExplainHide=QJsonObject{{"version",1},{"action","hide"},
        {"scope","explain"},{"identity",collisionExplainIdentity}};
    assert(collisionViewer.message(collisionExplainHide));
    assert(collisionTabs->count()==2&&collisionTabs->currentIndex()==1&&
        collisionBrowser->toPlainText().contains(QStringLiteral("Second branch")));
    collisionTabs->setCurrentIndex(0);
    assert(collisionBrowser->toPlainText().contains(QStringLiteral("First branch")));
    const auto afterCollisionApply=collisionReverse.size();
    collisionTabs->setCurrentIndex(1);
    assert(collisionReverse.size()==afterCollisionApply);
    assert(collisionBrowser->toPlainText().contains(QStringLiteral("Second branch")));
    collisionTabs->setCurrentIndex(0);
    clickText(QStringLiteral("First branch"));
    const auto firstBranchAction=collisionReverse.back();
    assert(firstBranchAction["action"]=="navigate"&&
        firstBranchAction["pageToken"]=="span-result-7-0-32"&&
        firstBranchAction["revision"]==32&&
        firstBranchAction["identity"].toObject()["dictionaryId"]=="electronic:0");
    const auto cancelFirstBranch=QJsonObject{{"version",1},{"action","navigation"},
        {"token",firstBranchAction["token"]},{"requestToken",firstBranchAction["requestToken"]},
        {"identity",firstBranchAction["identity"]},{"word",firstBranchAction["word"]},
        {"miss",false},{"cancel",true}};
    assert(collisionViewer.message(cancelFirstBranch));
    collisionTabs->setCurrentIndex(1);
    clickText(QStringLiteral("Second branch"));
    assert(collisionReverse.back()["action"]=="navigate"&&
        collisionReverse.back()["pageToken"]=="span-result-7-1-33"&&
        collisionReverse.back()["revision"]==33&&
        collisionReverse.back()["identity"].toObject()["dictionaryId"]=="electronic:0");
    collisionViewer.close();
    // A pre-negotiation engine omits page receipts. Keep its historical
    // one-result display and root-click request shape; do not require or emit
    // apply acknowledgments until the initial span display opts in.
    std::vector<QJsonObject> legacyReverse;
    Viewer legacySpan({},[&](const QJsonObject &request){legacyReverse.push_back(request);return true;});
    auto legacyDisplay=spanDisplay;
    legacyDisplay.remove("applyAck"); legacyDisplay.remove("pageToken"); legacyDisplay.remove("revision");
    assert(legacySpan.message(legacyDisplay)&&legacySpan.isVisible()&&legacyReverse.empty());
    auto *legacyBrowser=legacySpan.findChild<QTextBrowser*>();assert(legacyBrowser);
    auto legacyCursor=legacyBrowser->document()->find(QStringLiteral("First link"));assert(!legacyCursor.isNull());
    auto legacyHandle=QUrl(legacyCursor.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(legacyBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,legacyHandle)));
    assert(legacyReverse.size()==1&&legacyReverse.back()["action"]=="navigate"&&
        legacyReverse.back().value("pageToken").isUndefined()&&legacyReverse.back().value("revision").isUndefined());
    auto legacyAction=legacyReverse.back();
    QJsonObject legacyResult{{"version",1},{"action","navigation"},{"token",legacyAction["token"]},
        {"requestToken",legacyAction["requestToken"]},{"identity",legacyAction["identity"]},
        {"word",legacyAction["word"]},{"miss",false},
        {"dictionary",QJsonObject{{"id","electronic:0"},{"name","Old engine result"},
            {"format","atok"},{"body","<A href=\"legacy-next\">Legacy next</A>"}}}};
    assert(legacySpan.message(legacyResult)&&legacyBrowser->toPlainText().contains("Legacy next"));
    auto *legacyTabs=legacySpan.findChild<QTabBar*>();assert(legacyTabs&&legacyTabs->count()==2);
    assert(legacyTabs->currentIndex()==0&&legacyTabs->tabText(0)==QStringLiteral("Old engine result")&&
        legacyTabs->tabText(1)==QStringLiteral("Other source"));
    assert(legacyReverse.size()==1); // no unnegotiated apply receipt
    auto legacyNext=legacyBrowser->document()->find(QStringLiteral("Legacy next"));assert(!legacyNext.isNull());
    assert(QMetaObject::invokeMethod(legacyBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(legacyNext.charFormat().anchorHref()))));
    assert(legacyReverse.size()==2&&legacyReverse.back().value("pageToken").isUndefined()&&
        legacyReverse.back().value("revision").isUndefined());
    legacySpan.close();
    // Refreshing a span snapshot can preserve a user-selected non-identity
    // source. Its fresh root receipt must name the actual visible source,
    // not the identity.dictionaryId selected by the engine.
    std::vector<QJsonObject> refreshReverse;
    Viewer refreshViewer({},[&](const QJsonObject &request){refreshReverse.push_back(request);return true;});
    auto refreshDisplay=spanDisplay;
    refreshDisplay["token"]="70";
    auto refreshIdentity=spanIdentity;
    refreshIdentity["compositionGeneration"]=70;
    refreshDisplay["identity"]=refreshIdentity;
    refreshDisplay["pageToken"]="span-page-7-3-70";
    assert(refreshViewer.message(refreshDisplay)&&refreshReverse.size()==1);
    refreshReverse.clear();
    auto refreshIdentity2=refreshIdentity;
    refreshIdentity2["compositionGeneration"]=71;
    refreshIdentity2["dictionaryId"]="span-only:1";
    refreshDisplay["token"]="71";
    refreshDisplay["identity"]=refreshIdentity2;
    refreshDisplay["pageToken"]="span-page-7-3-71";
    refreshDisplay["revision"]=71;
    assert(refreshViewer.message(refreshDisplay));
    assert(refreshReverse.size()==1&&refreshReverse.back()["action"]=="navigation-applied"&&
        refreshReverse.back()["identity"].toObject()["dictionaryId"]=="span-only:0"&&
        refreshReverse.back()["pageToken"]=="span-page-7-3-71:span-only:0"&&
        refreshReverse.back()["revision"]==71);
    auto *refreshTabs=refreshViewer.findChild<QTabBar*>();assert(refreshTabs&&refreshTabs->currentIndex()==0);
    auto *refreshBrowser=refreshViewer.findChild<QTextBrowser*>();assert(refreshBrowser);
    auto refreshedCursor=refreshBrowser->document()->find(QStringLiteral("First link"));
    assert(!refreshedCursor.isNull());
    assert(QMetaObject::invokeMethod(refreshBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(refreshedCursor.charFormat().anchorHref()))));
    assert(refreshReverse.size()==2&&refreshReverse.back()["action"]=="navigate"&&
        refreshReverse.back()["identity"].toObject()["dictionaryId"]=="span-only:0"&&
        refreshReverse.back()["pageToken"]=="span-page-7-3-71:span-only:0");
    refreshViewer.close();
    // In the shared detail/explain tab bar, explanation slots have no span
    // receipt. Removing an explain tab must keep page tokens aligned with the
    // remaining link-result tab so its next click uses that page's token.
    std::vector<QJsonObject> explainLinkReverse;
    Viewer explainLinkViewer({},[&](const QJsonObject &request){explainLinkReverse.push_back(request);return true;});
    auto explainLinkDisplay=spanDisplay;
    explainLinkDisplay["token"]="80";
    auto explainLinkIdentity=spanIdentity;
    explainLinkIdentity["compositionGeneration"]=80;
    explainLinkDisplay["identity"]=explainLinkIdentity;
    explainLinkDisplay["pageToken"]="span-page-7-3-80";
    explainLinkDisplay["revision"]=80;
    assert(explainLinkViewer.message(explainLinkDisplay));
    const QJsonObject explainIdentity{{"session",7},{"contextGeneration",3},
        {"compositionGeneration",80},{"ordinal",0},{"dictionaryId","explain"},
        {"targetKind","explain"}};
    QJsonObject explainDisplay{{"version",1},{"action","display"},{"scope","explain"},
        {"token","explain-80"},{"identity",explainIdentity},{"format","explain"},
        {"kind","Correction explanation"},{"heading","Explanation"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","explain"},{"name","Explanation"},
            {"format","explain"},{"body","title\nbody\nexample\nnote"},
            {"lines",QJsonArray{
                QJsonObject{{"type",2},{"text","Ti"},{"spans","00"}},
                QJsonObject{{"type",0},{"text","Explanation body"},{"spans","0000000000000000"}},
                QJsonObject{{"type",3},{"text","Ex"},{"spans","00"}},
                QJsonObject{{"type",4},{"text","Nt"},{"spans","00"}}}}}}}};
    auto *explainLinkTabs=explainLinkViewer.findChild<QTabBar*>();assert(explainLinkTabs&&explainLinkTabs->count()==2);
    explainLinkTabs->setCurrentIndex(0);
    auto *explainLinkBrowser=explainLinkViewer.findChild<QTextBrowser*>();assert(explainLinkBrowser);
    auto linkZero=explainLinkBrowser->document()->find(QStringLiteral("First link"));assert(!linkZero.isNull());
    assert(QMetaObject::invokeMethod(explainLinkBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(linkZero.charFormat().anchorHref()))));
    assert(explainLinkReverse.back()["action"]=="navigate");
    auto linkZeroAction=explainLinkReverse.back();
    assert(explainLinkViewer.message(explainDisplay));
    assert(explainLinkTabs->count()==3&&explainLinkTabs->tabText(0)==QStringLiteral("Explanation"));
    QJsonObject linkZeroResult{{"version",1},{"action","navigation"},{"token",linkZeroAction["token"]},
        {"requestToken",linkZeroAction["requestToken"]},{"identity",linkZeroAction["identity"]},
        {"word",linkZeroAction["word"]},{"miss",false},{"pageToken","span-result-7-0-81"},
        {"revision",81},{"applyAck",true},
        {"dictionary",QJsonObject{{"id","electronic:0"},{"name","Linked page"},
            {"format","atok"},{"body","<A href=\"next-word\">Next link</A>"}}}};
    assert(explainLinkViewer.message(linkZeroResult));
    auto explainHide=QJsonObject{{"version",1},{"action","hide"},{"scope","explain"},
        {"identity",explainIdentity}};
    assert(explainLinkViewer.message(explainHide));
    assert(explainLinkTabs->count()==2);
    assert(explainLinkTabs->currentIndex()==0);
    auto pageIdentity=linkZeroAction["identity"].toObject();
    pageIdentity["dictionaryId"]="electronic:0";
    pageIdentity["targetKind"]="span";
    const auto pageMessage=QJsonObject{{"version",1},{"action","next"},{"identity",pageIdentity}};
    assert(explainLinkViewer.message(pageMessage));
    assert(explainLinkTabs->currentIndex()==1);
    explainLinkTabs->setCurrentIndex(0);
    auto nextCursor=explainLinkBrowser->document()->find(QStringLiteral("Next link"));assert(!nextCursor.isNull());
    assert(QMetaObject::invokeMethod(explainLinkBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(nextCursor.charFormat().anchorHref()))));
    assert(explainLinkReverse.back()["action"]=="navigate"&&
        explainLinkReverse.back()["identity"].toObject()["dictionaryId"]=="electronic:0"&&
        explainLinkReverse.back()["pageToken"]=="span-result-7-0-81"&&
        explainLinkReverse.back()["revision"]==81);
    auto explainDisplayAgain=explainDisplay;
    auto explainIdentityAgain=explainIdentity;
    explainIdentityAgain["compositionGeneration"]=81;
    explainDisplayAgain["identity"]=explainIdentityAgain;
    explainDisplayAgain["token"]="explain-81";
    assert(explainLinkViewer.message(explainDisplayAgain));
    const auto reverseCountBeforeCollision=explainLinkReverse.size();
    const auto collisionResult=QJsonObject{{"version",1},{"action","navigation"},
        {"token",explainLinkReverse.back()["token"]},
        {"requestToken",explainLinkReverse.back()["requestToken"]},
        {"identity",explainLinkReverse.back()["identity"]},
        {"word",explainLinkReverse.back()["word"]},{"miss",false},
        {"pageToken","collision-page"},{"revision",82},{"applyAck",true},
        {"dictionary",QJsonObject{{"id","explain"},{"name","Collision"},
            {"format","atok"},{"body","must not replace explanation"}}}};
    assert(explainLinkViewer.message(collisionResult));
    assert(explainLinkReverse.size()==reverseCountBeforeCollision);
    assert(explainLinkTabs->count()==3&&explainLinkTabs->tabText(0)==QStringLiteral("Explanation"));
    const auto validMultiHopResult=QJsonObject{{"version",1},{"action","navigation"},
        {"token",explainLinkReverse.back()["token"]},
        {"requestToken",explainLinkReverse.back()["requestToken"]},
        {"identity",explainLinkReverse.back()["identity"]},
        {"word",explainLinkReverse.back()["word"]},{"miss",false},
        {"pageToken","span-result-7-0-82"},{"revision",82},{"applyAck",true},
        {"dictionary",QJsonObject{{"id","electronic:1"},{"name","Second link page"},
            {"format","atok"},{"body","<A href=\"third-word\">Third link</A>"}}}};
    assert(explainLinkViewer.message(validMultiHopResult));
    assert(explainLinkReverse.size()==reverseCountBeforeCollision+1&&
        explainLinkReverse.back()["action"]=="navigation-applied"&&
        explainLinkReverse.back()["pageToken"]=="span-result-7-0-82"&&
        explainLinkReverse.back()["revision"]==82);
    auto linkedPageIdentity=explainLinkReverse.back()["identity"].toObject();
    linkedPageIdentity["dictionaryId"]="electronic:1";
    linkedPageIdentity["targetKind"]="span";
    const auto linkedPageMessage=QJsonObject{{"version",1},{"action","next"},
        {"identity",linkedPageIdentity}};
    assert(explainLinkViewer.message(linkedPageMessage));
    explainLinkTabs->setCurrentIndex(0);
    assert(explainLinkBrowser->toPlainText().contains(QStringLiteral("Explanation body")));
    explainLinkTabs->setCurrentIndex(1);
    auto thirdCursor=explainLinkBrowser->document()->find(QStringLiteral("Third link"));
    assert(!thirdCursor.isNull());
    assert(QMetaObject::invokeMethod(explainLinkBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(thirdCursor.charFormat().anchorHref()))));
    assert(explainLinkReverse.back()["action"]=="navigate"&&
        explainLinkReverse.back()["pageToken"]=="span-result-7-0-82"&&
        explainLinkReverse.back()["revision"]==82);
    auto detailIdentityAgain=explainLinkIdentity;
    detailIdentityAgain["compositionGeneration"]=81;
    auto linkedDetailHide=QJsonObject{{"version",1},{"action","hide"},{"scope","detail"},
        {"identity",detailIdentityAgain}};
    assert(explainLinkViewer.message(linkedDetailHide));
    assert(explainLinkTabs->count()==1&&explainLinkViewer.isVisible());
    assert(explainLinkTabs->tabText(0)==QStringLiteral("Explanation"));
    assert(explainLinkBrowser->toPlainText().contains(QStringLiteral("Explanation body")));
    explainLinkViewer.close();
    // A pending span q27 must also survive explanation insertion followed by
    // hide before the response. Its original source slot and page receipt are
    // retained despite the temporary front-tab shift.
    std::vector<QJsonObject> hidePendingReverse;
    Viewer hidePendingViewer({},[&](const QJsonObject &request) {
        hidePendingReverse.push_back(request); return true;
    });
    auto hidePendingDisplay=spanDisplay;
    hidePendingDisplay["token"]="82";
    auto hidePendingIdentity=spanIdentity;
    hidePendingIdentity["compositionGeneration"]=82;
    hidePendingDisplay["identity"]=hidePendingIdentity;
    hidePendingDisplay["pageToken"]="span-page-7-3-82";
    hidePendingDisplay["revision"]=82;
    assert(hidePendingViewer.message(hidePendingDisplay));
    auto *hidePendingTabs=hidePendingViewer.findChild<QTabBar*>();
    auto *hidePendingBrowser=hidePendingViewer.findChild<QTextBrowser*>();
    assert(hidePendingTabs&&hidePendingBrowser&&hidePendingTabs->count()==2);
    hidePendingTabs->setCurrentIndex(0);
    auto hidePendingCursor=hidePendingBrowser->document()->find(QStringLiteral("First link"));
    assert(!hidePendingCursor.isNull());
    assert(QMetaObject::invokeMethod(hidePendingBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(hidePendingCursor.charFormat().anchorHref()))));
    const auto hidePendingAction=hidePendingReverse.back();
    assert(hidePendingAction["action"]=="navigate");
    auto pendingExplain=explainDisplay;
    auto pendingExplainIdentity=explainIdentity;
    pendingExplainIdentity["compositionGeneration"]=82;
    pendingExplain["identity"]=pendingExplainIdentity;
    pendingExplain["token"]="explain-82";
    assert(hidePendingViewer.message(pendingExplain)&&hidePendingTabs->count()==3);
    assert(hidePendingViewer.message(QJsonObject{{"version",1},{"action","hide"},{"scope","explain"},
        {"identity",pendingExplainIdentity}}));
    assert(hidePendingTabs->count()==2&&hidePendingTabs->currentIndex()==0);
    const QJsonObject hidePendingResult{{"version",1},{"action","navigation"},
        {"token",hidePendingAction["token"]},{"requestToken",hidePendingAction["requestToken"]},
        {"identity",hidePendingAction["identity"]},{"word",hidePendingAction["word"]},
        {"miss",false},{"pageToken","span-result-7-0-83"},{"revision",83},{"applyAck",true},
        {"dictionary",QJsonObject{{"id","electronic:0"},{"name","Linked pending hide"},
            {"format","atok"},{"body","<A href=\"after-hide\">After hide</A>"}}}};
    assert(hidePendingViewer.message(hidePendingResult));
    assert(hidePendingTabs->count()==2&&hidePendingTabs->currentIndex()==0);
    assert(hidePendingReverse.back()["action"]=="navigation-applied"&&
        hidePendingReverse.back()["pageToken"]=="span-result-7-0-83"&&
        hidePendingReverse.back()["revision"]==83);
    hidePendingTabs->setCurrentIndex(0);
    assert(hidePendingBrowser->toPlainText().contains(QStringLiteral("After hide")));
    auto afterHideIdentity=hidePendingAction["identity"].toObject();
    afterHideIdentity["dictionaryId"]="electronic:0";
    const auto afterHidePage=QJsonObject{{"version",1},{"action","next"},{"identity",afterHideIdentity}};
    assert(hidePendingViewer.message(afterHidePage));
    auto afterHideCursor=hidePendingBrowser->document()->find(QStringLiteral("After hide"));
    assert(!afterHideCursor.isNull());
    assert(QMetaObject::invokeMethod(hidePendingBrowser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(afterHideCursor.charFormat().anchorHref()))));
    assert(hidePendingReverse.back()["pageToken"]=="span-result-7-0-83"&&
        hidePendingReverse.back()["revision"]==83);
    // Removing several scoped tabs and crossing an input context must retire
    // every tab's prior page token before Qt emits any currentChanged signal.
    std::vector<QJsonObject> lifecycleReverse;
    Viewer lifecycle({},[&](const QJsonObject &request){lifecycleReverse.push_back(request);return true;});
    auto lifecycleDisplay=spanDisplay;
    lifecycleDisplay["token"]="40";
    lifecycleDisplay["identity"]=QJsonObject{{"session",7},{"contextGeneration",3},
        {"compositionGeneration",40},{"ordinal",0},{"dictionaryId","span-only:0"},
        {"targetKind","span"}};
    lifecycleDisplay["pageToken"]="span-page-7-3-40";
    assert(lifecycle.message(lifecycleDisplay)&&lifecycleReverse.size()==1);
    auto detailHide=QJsonObject{{"version",1},{"action","hide"},{"scope","detail"},
        {"identity",lifecycleDisplay["identity"]}};
    assert(lifecycle.message(detailHide)&&!lifecycle.isVisible());
    auto redisplay=lifecycleDisplay;
    redisplay["token"]="41";
    auto redisplayIdentity=redisplay["identity"].toObject();
    redisplayIdentity["compositionGeneration"]=41;
    redisplay["identity"]=redisplayIdentity;
    redisplay["pageToken"]="span-page-7-3-41";
    assert(lifecycle.message(redisplay)&&lifecycleReverse.size()==2&&
        lifecycleReverse.back()["pageToken"]=="span-page-7-3-41:span-only:0");
    auto *lifecycleTabs=lifecycle.findChild<QTabBar*>();assert(lifecycleTabs&&lifecycleTabs->count()==2);
    lifecycleTabs->setCurrentIndex(1);
    assert(lifecycleReverse.size()==3&&
        lifecycleReverse.back()["pageToken"]=="span-page-7-3-41:span-only:1"&&
        lifecycleReverse.back()["identity"].toObject()["dictionaryId"]=="span-only:1");
    auto contextDisplay=redisplay;
    contextDisplay["token"]="2";
    auto contextIdentity=contextDisplay["identity"].toObject();
    contextIdentity["contextGeneration"]=4; contextIdentity["compositionGeneration"]=2;
    contextDisplay["identity"]=contextIdentity;
    contextDisplay["pageToken"]="span-page-7-4-2";
    assert(lifecycle.message(contextDisplay)&&lifecycleReverse.size()==4&&
        lifecycleReverse.back()["pageToken"]=="span-page-7-4-2:span-only:0"&&
        lifecycleReverse.back()["identity"].toObject()["contextGeneration"]==4);
    lifecycle.close();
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
