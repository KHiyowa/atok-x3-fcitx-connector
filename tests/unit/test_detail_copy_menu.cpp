// The passive detail viewer must offer text copy without a Qt::Popup menu.
// Right-clicking a selection shows an in-window, non-focus child widget; the
// explicit copy item uses the browser's existing safe MIME extraction.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QClipboard>
#include <QContextMenuEvent>
#include <QMimeData>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QTimer>
#include <cassert>

namespace {
constexpr const char *kMenuName="detailCopyMenu";
constexpr const char *kItemName="detailCopyMenuItem";
constexpr const char *kConfirmItemName="detailConfirmMenuItem";

QJsonObject display(const QString &token,int generation,const QString &dictionaryId,
                    const QString &targetKind,int ordinal,const QString &body,
                    const QString &format=QStringLiteral("atok"))
{
    return {{"version",1},{"action","display"},{"token",token},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",generation},{"ordinal",ordinal},
            {"dictionaryId",dictionaryId},{"targetKind",targetKind}}},
        {"format",format},{"kind","辞書"},{"heading","見出し"},
        {"dictionaries",QJsonArray{QJsonObject{{"id",dictionaryId},{"name","辞書"},
            {"format",format},{"body",body}}}}};
}

QTextBrowser *browserOf(Viewer &viewer)
{
    auto *browser=viewer.findChild<QTextBrowser*>();
    assert(browser);
    return browser;
}

QWidget *menuOf(Viewer &viewer)
{
    return viewer.findChild<QWidget*>(QString::fromLatin1(kMenuName));
}

void selectText(QTextBrowser *browser,const QString &text)
{
    auto cursor=browser->document()->find(text);
    assert(!cursor.isNull());
    browser->setTextCursor(cursor);
    assert(browser->textCursor().hasSelection());
}

void sendContextMenu(QTextBrowser *browser,const QPoint &viewportPoint)
{
    // Before the implementation this path entered QTextBrowser's default
    // QMenu::exec(). Close that popup immediately so RED runs cannot hang.
    QTimer::singleShot(0,[]{ if(auto *popup=QApplication::activePopupWidget()) popup->close(); });
    const QPoint global=browser->viewport()->mapToGlobal(viewportPoint);
    // Model the platform's right-button press/release before the context-menu
    // event. The selection must survive this sequence unchanged.
    QMouseEvent press(QEvent::MouseButtonPress,viewportPoint,viewportPoint,global,
                      Qt::RightButton,Qt::RightButton,Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease,viewportPoint,viewportPoint,global,
                        Qt::RightButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(browser->viewport(),&press);
    QApplication::sendEvent(browser->viewport(),&release);
    const QPoint local=browser->viewport()->mapTo(browser,viewportPoint);
    QContextMenuEvent event(QContextMenuEvent::Mouse,local,global);
    QApplication::sendEvent(browser->viewport(),&event);
    QApplication::processEvents();
}

QPoint pointForCursor(QTextBrowser *browser,const QTextCursor &cursor)
{
    return browser->cursorRect(cursor).center();
}

void physicalPressDeliveredToViewport(Viewer &viewer,QTextBrowser *browser,QPushButton *item)
{
    // Model a compositor/QPA routing mismatch: the pointer is geometrically
    // over the child button, but both events arrive at the QTextBrowser
    // viewport. This must still invoke the safe copy route.
    const QPoint inViewer=item->mapTo(&viewer,item->rect().center());
    const QPoint inViewport=browser->viewport()->mapFrom(&viewer,inViewer);
    const QPoint global=browser->viewport()->mapToGlobal(inViewport);
    QMouseEvent press(QEvent::MouseButtonPress,inViewport,inViewport,global,
                      Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease,inViewport,inViewport,global,
                        Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(browser->viewport(),&press);
    QApplication::sendEvent(browser->viewport(),&release);
    QApplication::processEvents();
}

void physicalPressDeliveredToWindow(Viewer &viewer,QPushButton *item)
{
    auto *window=viewer.windowHandle();
    assert(window);
    const QPointF position(item->mapTo(&viewer,item->rect().center()));
    const QPointF global(window->mapToGlobal(position.toPoint()));
    QMouseEvent press(QEvent::MouseButtonPress,position,position,global,
                      Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease,position,position,global,
                        Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(window,&press);
    QApplication::sendEvent(window,&release);
    QApplication::processEvents();
}

void verifyCopyForIdentity(const QJsonObject &message,const QString &selection,
                           const QString &expected)
{
    Viewer viewer;
    assert(viewer.message(message));
    QApplication::processEvents();
    assert(viewer.isVisible());
    auto *browser=browserOf(viewer);
    selectText(browser,selection);
    QApplication::clipboard()->setText(QStringLiteral("clipboard-sentinel"));

    auto cursor=browser->document()->find(selection);
    sendContextMenu(browser,pointForCursor(browser,cursor));
    auto *menu=menuOf(viewer);
    assert(menu);
    assert(menu->isVisible());
    assert(!menu->isWindow());
    assert(menu->windowType()==Qt::Widget);
    assert(!menu->windowFlags().testFlag(Qt::Popup));
    assert(menu->focusPolicy()==Qt::NoFocus);
    assert(!QApplication::activePopupWidget());
    assert(!viewer.hasFocus()&&!browser->hasFocus()&&!menu->hasFocus());
    assert(browser->textCursor().hasSelection());
    assert(browser->textCursor().selectedText()==selection);
    assert(viewer.rect().contains(menu->geometry()));
    assert(viewer.findChildren<QMenu*>().isEmpty());

    auto *item=menu->findChild<QPushButton*>(QString::fromLatin1(kItemName));
    assert(item);
    assert(item->focusPolicy()==Qt::NoFocus);
    assert(!item->hasFocus());
    physicalPressDeliveredToWindow(viewer,item);
    assert(QApplication::clipboard()->text()==expected);
    assert(viewer.isVisible());
    assert(!menu->isVisible());
    assert(!viewer.hasFocus()&&!browser->hasFocus());
}

void verifyNoSelection()
{
    Viewer viewer;
    assert(viewer.message(display(QStringLiteral("none"),1,QStringLiteral("electronic:0"),
        QStringLiteral("candidate"),1,QStringLiteral("no selection body"))));
    QApplication::processEvents();
    assert(viewer.isVisible());
    auto *browser=browserOf(viewer);
    browser->setTextCursor(QTextCursor(browser->document()));
    assert(!browser->textCursor().hasSelection());
    QApplication::clipboard()->setText(QStringLiteral("clipboard-sentinel"));
    sendContextMenu(browser,QPoint(4,4));
    auto *menu=menuOf(viewer);
    assert(menu&&!menu->isVisible());
    assert(QApplication::clipboard()->text()==QStringLiteral("clipboard-sentinel"));
    assert(viewer.isVisible());
}

void verifyExplicitConfirm(const QString &token,int generation,const QString &dictionary,
                           const QString &target,int ordinal)
{
    Viewer viewer;
    std::vector<QJsonObject> sent;
    viewer.setInsertHandler([&](const QJsonObject &action) {
        sent.push_back(action);
        return true;
    });
    auto message=display(token,generation,dictionary,target,ordinal,
        QStringLiteral("<KWIC subst=\"safe text\">raw text</KWIC>"));
    auto displayIdentity=message["identity"].toObject();
    displayIdentity["session"]=17;
    displayIdentity["contextGeneration"]=23;
    message["identity"]=displayIdentity;
    message["insertCapability"]=1;
    assert(viewer.message(message));
    QApplication::processEvents();
    auto *browser=browserOf(viewer);
    selectText(browser,QStringLiteral("raw text"));
    QApplication::clipboard()->setText(QStringLiteral("clipboard-sentinel"));
    auto cursor=browser->document()->find(QStringLiteral("raw text"));
    sendContextMenu(browser,pointForCursor(browser,cursor));
    auto *menu=menuOf(viewer);
    assert(menu&&menu->isVisible());
    auto *copy=menu->findChild<QPushButton*>(QString::fromLatin1(kItemName));
    auto *confirm=menu->findChild<QPushButton*>(QString::fromLatin1(kConfirmItemName));
    assert(copy&&confirm);
    assert(copy->focusPolicy()==Qt::NoFocus&&confirm->focusPolicy()==Qt::NoFocus);
    physicalPressDeliveredToViewport(viewer,browser,confirm);
    QApplication::processEvents();
    assert(sent.size()==1);
    const auto action=sent.front();
    assert(action["version"].toInt()==1&&action["action"].toString()=="insert");
    assert(action["token"].toString()==token);
    assert(action["requestToken"].toString()==token+"-insert-1");
    const auto identity=action["identity"].toObject();
    assert(identity["session"].toInt()==17&&identity["contextGeneration"].toInt()==23);
    assert(identity["compositionGeneration"].toInt()==generation&&identity["ordinal"].toInt()==ordinal);
    assert(identity["activeTab"].toInt()==0);
    assert(identity["dictionaryId"].toString()==dictionary);
    assert(identity["targetKind"].toString()==target);
    assert(action["text"].toString()=="safe text");
    assert(QApplication::clipboard()->text()=="clipboard-sentinel");
    assert(!menu->isVisible());
}

void verifyConfirmWithExplainTab()
{
    Viewer viewer;
    std::vector<QJsonObject> sent;
    viewer.setInsertHandler([&](const QJsonObject &action){ sent.push_back(action); return true; });
    const QJsonObject explain{{"version",1},{"action","display"},{"scope","explain"},{"token","1"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},{"compositionGeneration",1},
            {"ordinal",0},{"dictionaryId","explain"},{"targetKind","explain"}}},
        {"format","explain"},{"kind","校正解説"},{"heading","校正解説"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","explain"},{"name","校正解説"},
            {"format","explain"},{"body","title\nbody"},{"lines",QJsonArray{
                QJsonObject{{"type",2},{"text","題名"},{"spans","00"}}}}}}}};
    assert(viewer.message(explain));
    auto message=display(QStringLiteral("explain-first"),2,QStringLiteral("electronic:0"),
        QStringLiteral("candidate"),1,QStringLiteral("detail body"));
    message["scope"]="detail";
    message["insertCapability"]=1;
    assert(viewer.message(message));
    QApplication::processEvents();
    auto *tabs=viewer.findChild<QTabBar*>();
    assert(tabs && tabs->count()==2);
    tabs->setCurrentIndex(1);
    auto *browser=browserOf(viewer);
    selectText(browser,QStringLiteral("detail body"));
    sendContextMenu(browser,pointForCursor(browser,browser->textCursor()));
    auto *menu=menuOf(viewer);
    assert(menu && menu->isVisible());
    auto *confirm=menu->findChild<QPushButton*>(QString::fromLatin1(kConfirmItemName));
    assert(confirm && confirm->isVisible());
    physicalPressDeliveredToViewport(viewer,browser,confirm);
    assert(sent.size()==1);
    const auto identity=sent.front()["identity"].toObject();
    assert(identity["dictionaryId"].toString()==QStringLiteral("electronic:0"));
    assert(identity["activeTab"].toInt()==0);
}

void verifyInsertIdentityAfterNavigation()
{
    std::vector<QJsonObject> navigations,insertions;
    Viewer viewer({},[&](const QJsonObject &action){navigations.push_back(action);return true;});
    viewer.setInsertHandler([&](const QJsonObject &action){insertions.push_back(action);return true;});
    auto message=display(QStringLiteral("after-navigation"),4,QStringLiteral("homonym"),
        QStringLiteral("candidate"),2,QStringLiteral("candidate"));
    auto displayIdentity=message["identity"].toObject();
    displayIdentity["session"]=17;
    displayIdentity["contextGeneration"]=23;
    message["identity"]=displayIdentity;
    message["insertCapability"]=1;
    message["dictionaries"]=QJsonArray{
        QJsonObject{{"id","homonym"},{"name","Candidate"},{"body","candidate"}},
        QJsonObject{{"id","source-a"},{"name","Source A"},{"format","atok"},
            {"body","<A href=\"provider-word\">Source link</A>"}}};
    assert(viewer.message(message));
    auto *tabs=viewer.findChild<QTabBar*>();assert(tabs&&tabs->count()==2);
    tabs->setCurrentIndex(1);
    auto *browser=browserOf(viewer);
    auto link=browser->document()->find(QStringLiteral("Source link"));assert(!link.isNull());
    assert(QMetaObject::invokeMethod(browser,"anchorClicked",Qt::DirectConnection,
        Q_ARG(QUrl,QUrl(link.charFormat().anchorHref()))));
    assert(navigations.size()==1);
    const auto request=navigations.back();
    auto result=QJsonObject{{"version",1},{"action","navigation"},
        {"token",request["token"]},{"requestToken",request["requestToken"]},
        {"identity",request["identity"]},{"word",request["word"]},{"miss",false},
        {"dictionary",QJsonObject{{"id","electronic:2"},{"name","New provider"},
            {"format","atok"},{"body","<KWIC subst=\"safe text\">raw provider text</KWIC>"}}}};
    assert(viewer.message(result));
    assert(tabs->count()==3&&tabs->currentIndex()==2);
    selectText(browser,QStringLiteral("raw provider text"));
    auto cursor=browser->document()->find(QStringLiteral("raw provider text"));
    sendContextMenu(browser,pointForCursor(browser,cursor));
    auto *menu=menuOf(viewer);assert(menu&&menu->isVisible());
    auto *confirm=menu->findChild<QPushButton*>(QString::fromLatin1(kConfirmItemName));
    assert(confirm);
    physicalPressDeliveredToViewport(viewer,browser,confirm);
    assert(insertions.size()==1);
    const auto identity=insertions.back()["identity"].toObject();
    assert(identity["activeTab"].toInt()==2);
    assert(identity["dictionaryId"].toString()==QStringLiteral("electronic:2"));
}

void verifyConfirmRejectsControls()
{
    Viewer viewer;
    std::vector<QJsonObject> sent;
    viewer.setInsertHandler([&](const QJsonObject &action){ sent.push_back(action); return true; });
    auto message=display(QStringLiteral("controls"),2,QStringLiteral("electronic:0"),
        QStringLiteral("candidate"),2,QStringLiteral("before<br>after"));
    message["insertCapability"]=1;
    assert(viewer.message(message));
    auto *browser=browserOf(viewer);
    browser->selectAll();
    QApplication::clipboard()->setText(QStringLiteral("clipboard-sentinel"));
    sendContextMenu(browser,QPoint(5,5));
    auto *confirm=menuOf(viewer)->findChild<QPushButton*>(QString::fromLatin1(kConfirmItemName));
    assert(confirm&&confirm->isVisible());
    confirm->click();
    QApplication::processEvents();
    assert(sent.empty());
    assert(QApplication::clipboard()->text()==QStringLiteral("clipboard-sentinel"));
}

void verifyConfirmBoundsAndCapabilityShape()
{
    {
        Viewer viewer;
        std::vector<QJsonObject> sent;
        viewer.setInsertHandler([&](const QJsonObject &action){ sent.push_back(action); return true; });
        auto message=display(QStringLiteral("oversize"),2,QStringLiteral("electronic:0"),
            QStringLiteral("candidate"),2,QString(4097,QLatin1Char('x')));
        message["insertCapability"]=1;
        assert(viewer.message(message));
        auto *browser=browserOf(viewer);
        browser->selectAll();
        sendContextMenu(browser,QPoint(5,5));
        auto *confirm=menuOf(viewer)->findChild<QPushButton*>(QString::fromLatin1(kConfirmItemName));
        assert(confirm&&confirm->isVisible());
        confirm->click();
        assert(sent.empty());
    }
    {
        Viewer viewer;
        auto message=display(QStringLiteral("bad-capability"),2,QStringLiteral("electronic:0"),
            QStringLiteral("candidate"),2,QStringLiteral("body"));
        message["insertCapability"]=true;
        assert(!viewer.message(message));
        assert(!viewer.isVisible());
    }
}

void verifyConfirmNotNegotiated()
{
    Viewer viewer;
    std::vector<QJsonObject> sent;
    viewer.setInsertHandler([&](const QJsonObject &action) { sent.push_back(action); return true; });
    auto message=display(QStringLiteral("legacy"),1,QStringLiteral("electronic:0"),
        QStringLiteral("candidate"),1,QStringLiteral("legacy body"));
    assert(viewer.message(message));
    auto *browser=browserOf(viewer);
    selectText(browser,QStringLiteral("legacy body"));
    sendContextMenu(browser,QPoint(5,5));
    auto *menu=menuOf(viewer);
    assert(menu&&menu->isVisible());
    auto *confirm=menu->findChild<QPushButton*>(QString::fromLatin1(kConfirmItemName));
    assert(confirm&&!confirm->isVisible());
    assert(sent.empty());
}

void verifyWindowWrapperWheelDismiss()
{
    Viewer viewer;
    assert(viewer.message(display(QStringLiteral("wheel-wrapper"),1,
        QStringLiteral("electronic:0"),QStringLiteral("candidate"),1,
        QStringLiteral("wheel wrapper body"))));
    QApplication::processEvents();
    auto *browser=browserOf(viewer);
    selectText(browser,QStringLiteral("wheel wrapper body"));
    auto cursor=browser->document()->find(QStringLiteral("wheel wrapper body"));
    sendContextMenu(browser,pointForCursor(browser,cursor));
    auto *menu=menuOf(viewer);
    assert(menu&&menu->isVisible());

    // Wheel events can propagate from the menu through the viewer itself;
    // viewer-local coordinates in this case are already menu-testable.
    const QPoint inside=menu->geometry().center();
    QWheelEvent viewerWheel(QPointF(inside),QPointF(viewer.mapToGlobal(inside)),
                            QPoint(),QPoint(0,-120),Qt::NoButton,Qt::NoModifier,
                            Qt::NoScrollPhase,false);
    QApplication::sendEvent(&viewer,&viewerWheel);
    assert(menu->isVisible());

    // The layer-shell/QPA path may deliver a wheel to a QWidgetWindow wrapper
    // object distinct from windowHandle(). Model its viewer-owned identity.
    auto *viewerWindow=viewer.windowHandle();
    assert(viewerWindow);
    QWheelEvent insideWheel(QPointF(inside),QPointF(viewerWindow->mapToGlobal(inside)),
                            QPoint(),QPoint(0,-120),Qt::NoButton,Qt::NoModifier,
                            Qt::NoScrollPhase,false);
    QApplication::sendEvent(viewerWindow,&insideWheel);
    assert(menu->isVisible());
    QWindow foreignWindow;
    const QPoint outside=menu->geometry().bottomRight()+QPoint(12,12);
    QWheelEvent foreignWheel(QPointF(outside),QPointF(outside),QPoint(),QPoint(0,-120),
                             Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(&foreignWindow,&foreignWheel);
    assert(menu->isVisible());

    QWindow wrapper;
    wrapper.setProperty("_atokx3ViewerIdentity",
                        QVariant::fromValue<QObject *>(&viewer));
    QWheelEvent wheel(QPointF(outside),QPointF(outside),QPoint(),QPoint(0,-120),
                      Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(&wrapper,&wheel);
    QApplication::processEvents();
    assert(!menu->isVisible());
    assert(viewer.isVisible());
}

void verifyDismissAndReposition()
{
    Viewer viewer;
    auto first=QJsonObject{{"id","homonym"},{"name","同音語"},{"format","atok"},
                           {"body","first dictionary body"}};
    auto second=QJsonObject{{"id","electronic:0"},{"name","電子"},{"format","atok"},
                            {"body","second dictionary body"}};
    auto message=QJsonObject{{"version",1},{"action","display"},{"token","tabs"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",1},{"ordinal",1},{"dictionaryId","homonym"},
            {"targetKind","candidate"}}},
        {"format","atok"},{"kind","辞書"},{"heading","見出し"},
        {"dictionaries",QJsonArray{first,second}}};
    assert(viewer.message(message));
    QApplication::processEvents();
    auto *browser=browserOf(viewer);
    auto *tabs=viewer.findChild<QTabBar*>();
    assert(tabs&&tabs->count()==2);
    selectText(browser,QStringLiteral("first dictionary body"));
    auto cursor=browser->document()->find(QStringLiteral("first dictionary body"));

    sendContextMenu(browser,pointForCursor(browser,cursor));
    auto *menu=menuOf(viewer);
    assert(menu&&menu->isVisible());
    const QPoint firstPosition=menu->pos();

    // A second right-click reuses the single menu and repositions it.
    sendContextMenu(browser,QPoint(browser->viewport()->width()-8,
                                   browser->viewport()->height()-8));
    assert(menuOf(viewer)==menu);
    assert(menu->isVisible());
    assert(viewer.findChildren<QWidget*>(QString::fromLatin1(kMenuName)).size()==1);
    assert(menu->pos()!=firstPosition);
    assert(viewer.rect().contains(menu->geometry()));

    auto *item=menu->findChild<QPushButton*>(QString::fromLatin1(kItemName));
    assert(item);
    QApplication::clipboard()->setText(QStringLiteral("clipboard-sentinel"));
    const QPoint menuPoint=item->mapTo(&viewer,item->rect().center());
    const QPoint outsidePoint(4,4);
    const QPoint outsideViewport=browser->viewport()->mapFrom(&viewer,outsidePoint);
    auto *viewerWindow=viewer.windowHandle();
    assert(viewerWindow);
    const QPointF windowMenuPoint(menuPoint);
    const QPointF windowOutsidePoint(outsidePoint);
    QMouseEvent windowDragPress(QEvent::MouseButtonPress,windowMenuPoint,windowMenuPoint,
                                QPointF(viewerWindow->mapToGlobal(menuPoint)),Qt::LeftButton,
                                Qt::LeftButton,Qt::NoModifier);
    QMouseEvent windowDragRelease(QEvent::MouseButtonRelease,windowOutsidePoint,windowOutsidePoint,
                                  QPointF(viewerWindow->mapToGlobal(outsidePoint)),Qt::LeftButton,
                                  Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(viewerWindow,&windowDragPress);
    QApplication::sendEvent(viewerWindow,&windowDragRelease);
    assert(QApplication::clipboard()->text()==QStringLiteral("clipboard-sentinel"));
    assert(menu->isVisible());

    // A foreign QWindow must not be interpreted in the viewer's coordinate
    // space, even when its local pointer position overlaps the menu rectangle.
    QWidget foreign;
    foreign.resize(viewer.size());
    foreign.show();
    QApplication::processEvents();
    auto *foreignWindow=foreign.windowHandle();
    assert(foreignWindow);
    QMouseEvent foreignPress(QEvent::MouseButtonPress,windowMenuPoint,windowMenuPoint,
                             QPointF(foreignWindow->mapToGlobal(menuPoint)),Qt::LeftButton,
                             Qt::LeftButton,Qt::NoModifier);
    QMouseEvent foreignRelease(QEvent::MouseButtonRelease,windowMenuPoint,windowMenuPoint,
                               QPointF(foreignWindow->mapToGlobal(menuPoint)),Qt::LeftButton,
                               Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(foreignWindow,&foreignPress);
    QApplication::sendEvent(foreignWindow,&foreignRelease);
    assert(QApplication::clipboard()->text()==QStringLiteral("clipboard-sentinel"));
    foreign.hide();
    if(!menu->isVisible()) sendContextMenu(browser,QPoint(4,4));
    assert(menu->isVisible());

    // A left press elsewhere in the window dismisses the menu.
    QMouseEvent press(QEvent::MouseButtonPress,outsideViewport,outsideViewport,
                      browser->viewport()->mapToGlobal(outsideViewport),Qt::LeftButton,
                      Qt::LeftButton,Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease,outsideViewport,outsideViewport,
                        browser->viewport()->mapToGlobal(outsideViewport),Qt::LeftButton,
                        Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(browser->viewport(),&press);
    QApplication::sendEvent(browser->viewport(),&release);
    QApplication::processEvents();
    assert(!menu->isVisible());

    // Switching tabs dismisses the menu as well.
    selectText(browser,QStringLiteral("first dictionary body"));
    cursor=browser->document()->find(QStringLiteral("first dictionary body"));
    sendContextMenu(browser,pointForCursor(browser,cursor));
    assert(menu->isVisible());
    tabs->setCurrentIndex(1);
    QApplication::processEvents();
    assert(!menu->isVisible());

    // A hide update dismisses the menu even before the window is hidden.
    selectText(browser,QStringLiteral("second dictionary body"));
    cursor=browser->document()->find(QStringLiteral("second dictionary body"));
    sendContextMenu(browser,pointForCursor(browser,cursor));
    assert(menu->isVisible());
    auto hide=QJsonObject{{"version",1},{"action","hide"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",1},{"ordinal",0},
            {"dictionaryId","electronic:0"},{"targetKind","candidate"}}}};
    assert(viewer.message(hide));
    QApplication::processEvents();
    assert(!viewer.isVisible());
    assert(!menu->isVisible());
}

void verifyKwicImageAndLink()
{
    // KWIC copy keeping the existing substitution rule.
    {
        auto entry=QJsonObject{{"id","electronic:0"},{"name","KWIC"},{"format","atok"},
            {"body","<KWIC subst=\"first copy\">same text</KWIC> tail"}};
        auto message=display(QStringLiteral("kwic"),1,QStringLiteral("electronic:0"),
            QStringLiteral("candidate"),1,entry["body"].toString());
        message["dictionaries"]=QJsonArray{entry};
        Viewer viewer;
        assert(viewer.message(message));
        QApplication::processEvents();
        auto *browser=browserOf(viewer);
        selectText(browser,QStringLiteral("same text"));
        QApplication::clipboard()->setText(QStringLiteral("clipboard-sentinel"));
        auto cursor=browser->document()->find(QStringLiteral("same text"));
        sendContextMenu(browser,pointForCursor(browser,cursor));
        auto *item=menuOf(viewer)->findChild<QPushButton*>(QString::fromLatin1(kItemName));
        assert(item);
        physicalPressDeliveredToViewport(viewer,browser,item);
        assert(QApplication::clipboard()->text()==QStringLiteral("first copy"));
    }
    // Protected images stay out of the copied MIME while text survives.
    {
        auto entry=QJsonObject{{"id","electronic:0"},{"name","Image"},{"format","atok"},
            {"body","before<IMG source=99 copycontrol=\"true\" />after"},
            {"resources",QJsonArray{QJsonObject{{"type",3},{"key",99},{"format",1},
                {"text",""},
                {"data","R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"}}}}};
        auto message=display(QStringLiteral("image"),1,QStringLiteral("electronic:0"),
            QStringLiteral("candidate"),1,entry["body"].toString());
        message["dictionaries"]=QJsonArray{entry};
        Viewer viewer;
        assert(viewer.message(message));
        QApplication::processEvents();
        auto *browser=browserOf(viewer);
        browser->selectAll();
        assert(browser->textCursor().hasSelection());
        QApplication::clipboard()->setText(QStringLiteral("clipboard-sentinel"));
        sendContextMenu(browser,pointForCursor(browser,browser->textCursor()));
        auto *item=menuOf(viewer)->findChild<QPushButton*>(QString::fromLatin1(kItemName));
        assert(item);
        physicalPressDeliveredToViewport(viewer,browser,item);
        const auto *mime=QApplication::clipboard()->mimeData();
        assert(mime);
        assert(!mime->hasImage());
        assert(!mime->html().contains(QStringLiteral("atok-image:")));
        assert(!mime->text().contains(QStringLiteral("atok-image:")));
        assert(mime->text().contains(QStringLiteral("before")));
        assert(mime->text().contains(QStringLiteral("after")));
    }
    // Right-clicking a link must never navigate; copy is the only action.
    {
        std::vector<QUrl> opened;
        std::vector<QJsonObject> navigations;
        Viewer viewer([&](const QUrl &url){opened.push_back(url);return true;},
                      [&](const QJsonObject &action){navigations.push_back(action);return true;});
        auto entry=QJsonObject{{"id","electronic:0"},{"name","Links"},{"format","atok"},
            {"body","<URL href=\"https://example.invalid/copy-menu\">Open example</URL>"}};
        auto message=display(QStringLiteral("link"),1,QStringLiteral("electronic:0"),
            QStringLiteral("candidate"),1,entry["body"].toString());
        message["dictionaries"]=QJsonArray{entry};
        assert(viewer.message(message));
        QApplication::processEvents();
        auto *browser=browserOf(viewer);
        auto cursor=browser->document()->find(QStringLiteral("Open example"));
        assert(!cursor.isNull());
        // No selection: the menu stays hidden and no navigation is produced.
        browser->setTextCursor(QTextCursor(browser->document()));
        sendContextMenu(browser,pointForCursor(browser,cursor));
        assert(!menuOf(viewer)->isVisible());
        assert(opened.empty()&&navigations.empty());
        // With a selection, using the menu copies and still does not navigate.
        selectText(browser,QStringLiteral("Open example"));
        cursor=browser->document()->find(QStringLiteral("Open example"));
        sendContextMenu(browser,pointForCursor(browser,cursor));
        auto *menu=menuOf(viewer);
        assert(menu->isVisible());
        auto *item=menu->findChild<QPushButton*>(QString::fromLatin1(kItemName));
        assert(item);
        item->click();
        QApplication::processEvents();
        assert(QApplication::clipboard()->text()==QStringLiteral("Open example"));
        assert(opened.empty()&&navigations.empty());
        assert(viewer.isVisible()&&!viewer.hasFocus()&&!browser->hasFocus());
    }
}
} // namespace

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    // Type 22/window detail: electronic:N with a span identity (ordinal 0).
    verifyCopyForIdentity(display(QStringLiteral("type22"),1,QStringLiteral("electronic:0"),
        QStringLiteral("span"),0,QStringLiteral("type22 electronic body")),
        QStringLiteral("type22 electronic body"),QStringLiteral("type22 electronic body"));
    // Type 26: span-only:N with a span identity (ordinal 0).
    verifyCopyForIdentity(display(QStringLiteral("type26"),1,QStringLiteral("span-only:0"),
        QStringLiteral("span"),0,QStringLiteral("type26 span only body")),
        QStringLiteral("type26 span only body"),QStringLiteral("type26 span only body"));
    // Ordinary candidate detail: electronic:N with a candidate identity.
    verifyCopyForIdentity(display(QStringLiteral("candidate"),1,QStringLiteral("electronic:0"),
        QStringLiteral("candidate"),1,QStringLiteral("candidate electronic body")),
        QStringLiteral("candidate electronic body"),QStringLiteral("candidate electronic body"));
    verifyNoSelection();
    verifyExplicitConfirm(QStringLiteral("confirm-candidate"),7,QStringLiteral("electronic:0"),
                          QStringLiteral("candidate"),3);
    verifyExplicitConfirm(QStringLiteral("confirm-q22"),8,QStringLiteral("electronic:0"),
                          QStringLiteral("span"),0);
    verifyExplicitConfirm(QStringLiteral("confirm-q26"),9,QStringLiteral("span-only:0"),
                          QStringLiteral("span"),0);
    verifyConfirmWithExplainTab();
    verifyInsertIdentityAfterNavigation();
    verifyConfirmRejectsControls();
    verifyConfirmBoundsAndCapabilityShape();
    verifyConfirmNotNegotiated();
    verifyWindowWrapperWheelDismiss();
    verifyDismissAndReposition();
    verifyKwicImageAndLink();
    return 0;
}
