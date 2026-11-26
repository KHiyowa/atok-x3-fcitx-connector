#define main explain_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QTextBrowser>
#include <cassert>

static QJsonObject display(std::uint64_t generation,const QJsonArray &lines) {
    return QJsonObject{{"version",1},{"action","display"},{"scope","explain"},{"token",QString::number(generation)},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",static_cast<double>(generation)},{"ordinal",0},
            {"dictionaryId","explain"},{"targetKind","explain"}}},
        {"format","explain"},{"kind","校正解説"},{"heading","校正解説"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","explain"},{"name","校正解説"},
            {"format","explain"},{"body","title\nbody\nexample\nnote"},{"lines",lines}}}}};
}
static QJsonObject detailDisplay(std::uint64_t generation,QString body=QStringLiteral("辞典本文")) {
    return QJsonObject{{"version",1},{"action","display"},{"scope","detail"},
        {"token",QStringLiteral("detail-%1").arg(generation)},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",static_cast<double>(generation)},{"ordinal",1},
            {"dictionaryId","homonym"},{"targetKind","candidate"}}},
        {"format","plain"},{"kind","詳細"},{"heading","詳細"},
        {"dictionaries",QJsonArray{
            QJsonObject{{"id","homonym"},{"name","同音語情報"},{"body","用例本文"}},
            QJsonObject{{"id","electronic:0"},{"name","辞典"},{"body",body}}}}};
}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    Viewer viewer;
    const QJsonArray lines{
        QJsonObject{{"type",2},{"text","題名"},{"spans","00"}},
        QJsonObject{{"type",0},{"text","拝読いただきたい"},{"spans","00111100"}},
        QJsonObject{{"type",3},{"text","例示"},{"spans","00"}},
        QJsonObject{{"type",4},{"text","注記"},{"spans","00"}}};
    {
        Viewer home;
        auto root=detailDisplay(1,QStringLiteral("最初の本文"));
        auto identity=root["identity"].toObject();
        identity["ordinal"]=0;
        identity["dictionaryId"]="electronic:0";
        identity["targetKind"]="span";
        root["identity"]=identity;
        root["dictionaries"]=QJsonArray{
            QJsonObject{{"id","electronic:0"},{"name","辞典0"},{"body","最初の本文"}},
            QJsonObject{{"id","electronic:1"},{"name","辞典1"},{"body","別の本文"}}};
        assert(home.message(root));
        assert(home.message(display(1,lines)));
        auto *homeTabs=home.findChild<QTabBar*>();
        auto *homeBrowser=home.findChild<QTextBrowser*>();
        assert(homeTabs && homeBrowser && homeTabs->count()==3);
        homeTabs->setCurrentIndex(0);
        auto replay=root;
        identity["compositionGeneration"]=2;
        replay["identity"]=identity;
        replay["token"]="2";
        replay["forceSelectIdentity"]=true;
        assert(home.message(replay));
        assert(homeTabs->currentIndex()==1);
        assert(homeBrowser->toPlainText().contains(QStringLiteral("最初の本文")));
        assert(homeTabs->tabText(0)==QStringLiteral("校正解説"));
    }
    {
        Viewer order;
        assert(order.message(detailDisplay(1)));
        assert(order.message(display(1,lines)));
        auto *orderedTabs=order.findChild<QTabBar*>(); assert(orderedTabs && orderedTabs->count()==3);
        assert(orderedTabs->tabText(0)==QStringLiteral("校正解説"));
        assert(orderedTabs->tabText(1)==QStringLiteral("同音語情報"));
        assert(orderedTabs->tabText(2)==QStringLiteral("辞典"));
        auto selectDictionary=QJsonObject{{"version",1},{"action","select"},{"scope","detail"},
            {"identity",detailDisplay(1)["identity"]},{"family",2},{"targetDictionaryId","electronic:0"}};
        assert(order.message(selectDictionary) && orderedTabs->currentIndex()==2);
        auto page=QJsonObject{{"version",1},{"action","next"},{"identity",detailDisplay(1)["identity"]}};
        assert(order.message(page) && orderedTabs->currentIndex()==1);
        assert(order.message(page) && orderedTabs->currentIndex()==2);
        assert(order.message(page) && orderedTabs->currentIndex()==1);
        assert(order.message(QJsonObject{{"version",1},{"action","hide"},{"scope","explain"},
            {"identity",display(1,lines)["identity"]}}));
        assert(orderedTabs->count()==2 && orderedTabs->tabText(0)==QStringLiteral("同音語情報"));
        assert(order.message(display(2,lines)));
        assert(orderedTabs->count()==3 && orderedTabs->tabText(0)==QStringLiteral("校正解説"));
    }
    {
        Viewer notified;
        auto preferred=detailDisplay(1);
        auto identity=preferred["identity"].toObject();identity["dictionaryId"]="electronic:0";
        preferred["identity"]=identity;
        assert(notified.message(preferred));
        auto *notifiedTabs=notified.findChild<QTabBar*>();assert(notifiedTabs);
        assert(notifiedTabs->currentIndex()==1); // detail-only view
        assert(notified.message(display(1,lines)) && notifiedTabs->count()==3);
        assert(notifiedTabs->currentIndex()==2); // LE-selected dictionary survives insertion at the front.
        auto next=QJsonObject{{"version",1},{"action","next"},{"identity",identity}};
        assert(notified.message(next) && notifiedTabs->currentIndex()==1); // wrap within detail only.
        assert(notified.message(next) && notifiedTabs->currentIndex()==2);
        assert(notified.message(next) && notifiedTabs->currentIndex()==1);
        auto selectExplain=QJsonObject{{"version",1},{"action","select"},{"scope","explain"},
                                       {"identity",display(1,lines)["identity"]}};
        assert(notified.message(selectExplain) && notifiedTabs->currentIndex()==0);
        auto selectHomonym=QJsonObject{{"version",1},{"action","select"},{"scope","detail"},
                                       {"identity",identity},{"family",1}};
        assert(notified.message(selectHomonym) && notifiedTabs->currentIndex()==1);
        auto selectElectronic=QJsonObject{{"version",1},{"action","select"},{"scope","detail"},
                                          {"identity",identity},{"family",2},{"targetDictionaryId","electronic:0"}};
        assert(notified.message(selectElectronic) && notifiedTabs->currentIndex()==2);
        auto staleSelect=selectHomonym;
        auto staleIdentity=identity; staleIdentity["compositionGeneration"]=2; staleSelect["identity"]=staleIdentity;
        assert(notified.message(staleSelect) && notifiedTabs->currentIndex()==2);
        identity["ordinal"]=0;
        assert(notified.message(QJsonObject{{"version",1},{"action","hide"},{"scope","detail"},{"identity",identity}}));
        assert(notifiedTabs->count()==1 && notified.isVisible()); // unrelated explanation remains
    }
    /* Scoped displays arrive in both orders and retain independent bodies. */
    assert(viewer.message(detailDisplay(1)));
    assert(viewer.message(display(1,lines)));
    auto *tabs=viewer.findChild<QTabBar*>();
    auto *browser=viewer.findChild<QTextBrowser*>();
    assert(tabs && browser && tabs->count()==3);
    tabs->setCurrentIndex(1);
    assert(browser->toPlainText().contains(QStringLiteral("用例本文")));
    tabs->setCurrentIndex(2);
    assert(browser->toPlainText().contains(QStringLiteral("辞典本文")));
    tabs->setCurrentIndex(0);
    assert(browser->toPlainText().contains(QStringLiteral("拝読いただきたい")));
    /* A later detail update must preserve the user's selected explanation tab. */
    assert(viewer.message(detailDisplay(2,QStringLiteral("更新辞典本文"))));
    assert(tabs->currentIndex()==0 && browser->toPlainText().contains(QStringLiteral("拝読いただきたい")));
    auto staleDetailIdentity=detailDisplay(1)["identity"].toObject(); staleDetailIdentity["ordinal"]=0;
    auto staleDetailHide=QJsonObject{{"version",1},{"action","hide"},{"scope","detail"},
        {"identity",staleDetailIdentity}};
    assert(viewer.message(staleDetailHide));
    assert(tabs->count()==3);
    auto explainHide=QJsonObject{{"version",1},{"action","hide"},{"scope","explain"},
        {"identity",display(1,lines)["identity"]}};
    assert(viewer.message(explainHide));
    assert(viewer.isVisible() && tabs->count()==2);
    assert(viewer.message(detailDisplay(3,QStringLiteral("更新辞典本文"))));
    assert(tabs->count()==2); // A detail refresh must not resurrect hidden explanation.
    assert(viewer.message(display(2,lines)) && tabs->count()==3);
    tabs->setCurrentIndex(2);
    assert(browser->toPlainText().contains(QStringLiteral("更新辞典本文")));
    /* Reverse update order also composes; an explain update preserves selection. */
    tabs->setCurrentIndex(1);
    assert(viewer.message(display(3,lines)));
    assert(tabs->currentIndex()==1 && browser->toPlainText().contains(QStringLiteral("用例本文")));
    auto hideIdentity=detailDisplay(3)["identity"].toObject(); hideIdentity["ordinal"]=0;
    auto scopedHide=QJsonObject{{"version",1},{"action","hide"},{"scope","detail"},
        {"identity",hideIdentity}};
    assert(viewer.message(scopedHide));
    assert(viewer.isVisible() && tabs->count()==1);
    assert(browser->toPlainText().contains(QStringLiteral("拝読いただきたい")));
    /* Same-scope stale and tombstoned generations cannot restore removed tabs. */
    hideIdentity=detailDisplay(4)["identity"].toObject(); hideIdentity["ordinal"]=0;
    auto detailTombstone=QJsonObject{{"version",1},{"action","hide"},{"scope","detail"},
        {"identity",hideIdentity}};
    assert(viewer.message(detailTombstone));
    assert(viewer.message(detailDisplay(2)));
    assert(viewer.message(detailDisplay(4)));
    assert(tabs->count()==1 && browser->toPlainText().contains(QStringLiteral("拝読いただきたい")));
    assert(viewer.message(display(4,lines)));
    app.processEvents();
    browser=viewer.findChild<QTextBrowser*>(); assert(browser);
    assert(browser->toPlainText().contains(QStringLiteral("拝読いただきたい")));
    assert(browser->toHtml().contains(QStringLiteral("text-decoration: underline")));
    assert(viewer.windowTitle()==QStringLiteral("校正解説"));
    tabs=viewer.findChild<QTabBar*>(); assert(tabs && tabs->count()==1 && !tabs->isVisible());
    auto hide=QJsonObject{{"version",1},{"action","hide"},{"identity",QJsonObject{
        {"session",1},{"contextGeneration",1},{"compositionGeneration",4},
        {"ordinal",0},{"dictionaryId","explain"},{"targetKind","explain"}}}};
    assert(viewer.message(hide) && !viewer.isVisible());
    assert(viewer.message(display(4,lines)) && !viewer.isVisible()); // tombstoned generation cannot reopen
    assert(viewer.message(display(5,lines)));
    /* A new context invalidates both scoped snapshots, not just the sender. */
    auto nextContext=display(1,lines);
    auto nextIdentity=nextContext["identity"].toObject(); nextIdentity["contextGeneration"]=2;
    nextContext["identity"]=nextIdentity;
    assert(viewer.message(nextContext));
    assert(tabs->count()==1 && browser->toPlainText().contains(QStringLiteral("拝読いただきたい")));
    auto oldContext=detailDisplay(9);
    auto oldIdentity=oldContext["identity"].toObject(); oldIdentity["contextGeneration"]=1;
    oldContext["identity"]=oldIdentity;
    assert(viewer.message(oldContext));
    assert(tabs->count()==1 && browser->toPlainText().contains(QStringLiteral("拝読いただきたい")));
    /* WM close tombstones the visible scope; delayed data cannot reopen it. */
    viewer.close();
    assert(!viewer.isVisible());
    auto delayedExplain=display(1,lines);
    auto delayedIdentity=delayedExplain["identity"].toObject(); delayedIdentity["contextGeneration"]=2;
    delayedExplain["identity"]=delayedIdentity;
    assert(viewer.message(delayedExplain));
    assert(!viewer.isVisible());

    // An explanation update must not invalidate an in-flight detail traversal.
    QJsonObject navigationRequest;
    Viewer linked({},[&](const QJsonObject &request) { navigationRequest=request; return true; });
    auto linkedDetail=detailDisplay(1);
    auto linkedIdentity=linkedDetail["identity"].toObject(); linkedIdentity["dictionaryId"]="electronic:0";
    linkedDetail["identity"]=linkedIdentity; linkedDetail["format"]="atok";
    auto dictionaries=linkedDetail["dictionaries"].toArray();
    auto linkedEntry=dictionaries[1].toObject(); linkedEntry["format"]="atok";
    linkedEntry["body"]="<A href=\"linked\">linked</A>"; dictionaries[1]=linkedEntry;
    linkedDetail["dictionaries"]=dictionaries;
    assert(linked.message(linkedDetail));
    auto *linkedTabs=linked.findChild<QTabBar*>(); auto *linkedBrowser=linked.findChild<QTextBrowser*>();
    assert(linkedTabs && linkedBrowser); linkedTabs->setCurrentIndex(1);
    const auto anchor=linkedBrowser->document()->find("linked"); assert(!anchor.isNull());
    const auto href=anchor.charFormat().anchorHref(); assert(href.startsWith("atok-link:"));
    emit linkedBrowser->anchorClicked(QUrl(href));
    assert(navigationRequest.value("action").toString()=="navigate");
    assert(linked.message(display(1,lines)));
    QJsonObject responseIdentity{{"session",1},{"contextGeneration",1},
        {"compositionGeneration",1},{"ordinal",1},{"dictionaryId","electronic:0"}};
    auto response=QJsonObject{{"version",1},{"action","navigation"},{"identity",responseIdentity},
        {"token",navigationRequest.value("token")},{"requestToken",navigationRequest.value("requestToken")},
        {"word",navigationRequest.value("word")},{"miss",true}};
    assert(linked.message(response));
    assert(linkedTabs->count()==3);
    auto explainHideWhileNavigating=QJsonObject{{"version",1},{"action","hide"},{"scope","explain"},
        {"identity",display(1,lines)["identity"]}};
    assert(linked.message(explainHideWhileNavigating));
    assert(linkedTabs->count()==2);
    assert(linked.message(display(2,lines)) && linkedTabs->count()==3);
    // A new detail generation invalidates stale links and pending responses;
    // links rendered for generation 2 still navigate after an explain refresh.
    auto staleHref=href;
    linkedDetail["token"]="detail-2";
    linkedIdentity["compositionGeneration"]=2; linkedDetail["identity"]=linkedIdentity;
    assert(linked.message(linkedDetail));
    linkedTabs->setCurrentIndex(2);
    emit linkedBrowser->anchorClicked(QUrl(staleHref));
    assert(navigationRequest.value("identity").toObject().value("compositionGeneration").toDouble()==1);
    const auto gen2Anchor=linkedBrowser->document()->find("linked");
    const auto gen2Href=gen2Anchor.charFormat().anchorHref(); assert(gen2Href.startsWith("atok-link:2-"));
    emit linkedBrowser->anchorClicked(QUrl(gen2Href));
    assert(navigationRequest.value("identity").toObject().value("compositionGeneration").toDouble()==2);
    assert(linked.message(display(2,lines)));
    responseIdentity["compositionGeneration"]=2;
    response["identity"]=responseIdentity; response["token"]=navigationRequest.value("token");
    response["requestToken"]=navigationRequest.value("requestToken"); response["word"]=navigationRequest.value("word");
    assert(linked.message(response));
    // Even an explanation refresh while navigation is pending must leave the
    // detail request alive; scoped detail hide, in contrast, cancels it.
    linkedTabs->setCurrentIndex(2);
    const auto pendingAnchor=linkedBrowser->document()->find("linked");
    emit linkedBrowser->anchorClicked(QUrl(pendingAnchor.charFormat().anchorHref()));
    assert(navigationRequest.value("action").toString()=="navigate");
    assert(linked.message(display(3,lines)));
    auto linkedHideIdentity=linkedDetail["identity"].toObject(); linkedHideIdentity["ordinal"]=0;
    assert(linked.message(QJsonObject{{"version",1},{"action","hide"},{"scope","detail"},
        {"identity",linkedHideIdentity}}));
    responseIdentity["compositionGeneration"]=2;
    response["identity"]=responseIdentity;
    response["token"]=navigationRequest.value("token");
    response["requestToken"]=navigationRequest.value("requestToken");
    response["word"]=navigationRequest.value("word");
    assert(linked.message(response));
    {
        // Retain the original hide-before-response ordering as an independent
        // regression: explanation lifecycle changes must not cancel navigation.
        QJsonObject pending;
        Viewer hideBeforeResponse({},[&](const QJsonObject &request) { pending=request; return true; });
        auto detail=detailDisplay(1);
        auto detailIdentity=detail["identity"].toObject();
        detailIdentity["dictionaryId"]="electronic:0";
        detail["identity"]=detailIdentity;
        detail["format"]="atok";
        auto entries=detail["dictionaries"].toArray();
        auto entry=entries[1].toObject();
        entry["format"]="atok"; entry["body"]="<A href=\"pending\">pending link</A>";
        entries[1]=entry; detail["dictionaries"]=entries;
        assert(hideBeforeResponse.message(detail));
        auto *pendingTabs=hideBeforeResponse.findChild<QTabBar*>();
        auto *pendingBrowser=hideBeforeResponse.findChild<QTextBrowser*>();
        assert(pendingTabs&&pendingBrowser); pendingTabs->setCurrentIndex(1);
        const auto cursor=pendingBrowser->document()->find(QStringLiteral("pending link"));
        assert(!cursor.isNull());
        emit pendingBrowser->anchorClicked(QUrl(cursor.charFormat().anchorHref()));
        assert(pending.value("action")=="navigate");
        assert(hideBeforeResponse.message(display(1,lines)));
        auto hide=QJsonObject{{"version",1},{"action","hide"},{"scope","explain"},
            {"identity",display(1,lines)["identity"]}};
        assert(hideBeforeResponse.message(hide) && pendingTabs->count()==2);
        QJsonObject responseId{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",1},{"ordinal",1},{"dictionaryId","electronic:0"}};
        auto miss=QJsonObject{{"version",1},{"action","navigation"},{"identity",responseId},
            {"token",pending["token"]},{"requestToken",pending["requestToken"]},
            {"word",pending["word"]},{"miss",true}};
        assert(hideBeforeResponse.message(miss));
        assert(pendingTabs->count()==2);
    }
    auto badLines=lines; auto bad=badLines[1].toObject(); bad["spans"]="1"; badLines[1]=bad;
    assert(!viewer.message(display(6,badLines)));
    assert(!viewer.isVisible());
    {
        // The display token is only required to be a non-empty string; the
        // frame reader already bounds the whole message. Do not impose a
        // viewer-local byte/unit limit that the previous viewer did not have.
        Viewer longTokenViewer;
        auto longToken=display(1,lines);
        longToken["token"]=QString(2048,QLatin1Char('t'));
        assert(longTokenViewer.message(longToken));
    }
    {
        // A surrogate pair's two UTF-16 units share one underline flag.
        Viewer mismatchedPair;
        QString pairText;
        pairText.append(QChar(0xD83D));
        pairText.append(QChar(0xDE00));
        const QJsonArray pairLines{QJsonObject{{"type",0},{"text",pairText},{"spans","01"}}};
        assert(!mismatchedPair.message(display(1,pairLines)));
    }
    return 0;
}
