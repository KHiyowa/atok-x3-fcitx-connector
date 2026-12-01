#include "detail_model.h"
#include "detail_message.h"
#include "../ipc/detail_limits.h"
#include "audio_player.h"
#include "first_show_gate.h"
#include "layer_shell_surface.h"
#include "../fcitx5/trace_flags.h"

#include <QApplication>
#include <QBuffer>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QFontMetrics>
#include <QFrame>
#include <QPushButton>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QSocketNotifier>
#include <QTextBrowser>
#include <QTabBar>
#include <QTimer>
#include <QElapsedTimer>
#include <QMetaObject>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QScreen>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTextImageFormat>
#include <QDesktopServices>
#include <QUrl>
#include <QVariant>
#include <QVBoxLayout>
#include <QVector>
#include <QImage>
#include <QHash>
#include <QMimeData>
#include <QRegularExpression>
#include <QTextCursor>
#include <QWidget>
#include <QWindow>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <stdexcept>
#include <tuple>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
#include "kwin_placement_controller.h"
#include <memory>
#endif

using atok::detail::boundedString;
using atok::detail::integerField;
using atok::detail::maxJsonInteger;
using atok::detail::parseResources;
using atok::detail::strictBase64;

class SafeDocument final : public QTextDocument {
public:
    struct CopyRegion { int start=0; int end=0; QString replacement; };
    explicit SafeDocument(QObject *parent=nullptr):QTextDocument(parent) {}
    QHash<QUrl,QImage> images;
    // True means the native copycontrol flag applies to this opaque handle.
    // An unknown handle is treated as restricted rather than silently free.
    QHash<QUrl,bool> copyRestricted;
    QVector<CopyRegion> copyRegions;
    bool isCopyRestricted(const QUrl &url) const { return copyRestricted.value(url,true); }
    QVariant lookup(int type,const QUrl &url) const {
        if(type!=QTextDocument::ImageResource) return {};
        const auto found=images.constFind(url);
        return found==images.cend()?QVariant():QVariant(*found);
    }
protected:
    QVariant loadResource(int type, const QUrl &url) override { return lookup(type,url); }
};
class SafeBrowser final : public QTextBrowser {
public:
    using ContextMenuHandler = std::function<void(const QPoint &viewerPosition)>;
    explicit SafeBrowser(QWidget *parent=nullptr):QTextBrowser(parent) { setDocument(new SafeDocument(this)); }
    SafeDocument *safeDocument() const { return static_cast<SafeDocument *>(document()); }
    QVariant loadResource(int type,const QUrl &url) override { return safeDocument()->lookup(type,url); }
    void setContextMenuHandler(ContextMenuHandler handler) { contextMenuHandler_=std::move(handler); }
    QMimeData *selectionMimeData() const { return createMimeDataFromSelection(); }
protected:
    // Never fall back to QTextBrowser's default QMenu. That menu is a
    // Qt::Popup window and can take activation/focus away from the passive
    // detail window. A right-click only asks the viewer to show its own
    // non-focus child menu, and only while a text selection exists.
    void contextMenuEvent(QContextMenuEvent *event) override {
        event->accept();
        if(!contextMenuHandler_) return;
        contextMenuHandler_(textCursor().hasSelection()
            ? viewport()->mapTo(parentWidget(), event->pos()) : QPoint());
    }
    // Every Qt copy and drag route (edit action, keyboard, context menu and
    // startDrag) asks for mime data here. Protected images are dropped from a
    // temporary selection clone before any HTML is generated, so no image
    // handle, URL or pixel data can escape. Text, links and ordinary images
    // keep their normal selection behaviour.
    QMimeData *createMimeDataFromSelection() const override {
        const auto fragment=textCursor().selection();
        if(fragment.isEmpty()) return new QMimeData;
        QTextDocument copy;
        QTextCursor target(&copy);
        target.insertFragment(fragment);
        const int selectionStart=textCursor().selectionStart();
        const int selectionEnd=textCursor().selectionEnd();
        QVector<SafeDocument::CopyRegion> substitutions;
        for(const auto &region:safeDocument()->copyRegions) {
            if(region.start>=selectionStart && region.end<=selectionEnd && region.end>region.start)
                substitutions.push_back({region.start-selectionStart,region.end-selectionStart,region.replacement});
        }
        std::sort(substitutions.begin(),substitutions.end(),[](const auto &a,const auto &b){return a.start>b.start;});
        for(const auto &region:substitutions) {
            QTextCursor replace(&copy);
            replace.setPosition(std::clamp(region.start,0,copy.characterCount()-1));
            replace.setPosition(std::clamp(region.end,0,copy.characterCount()-1),QTextCursor::KeepAnchor);
            replace.insertText(region.replacement);
        }
        struct Range { int position; int length; };
        QVector<Range> protectedRanges;
        for(QTextBlock block=copy.begin();block.isValid();block=block.next()) {
            for(auto it=block.begin();!it.atEnd();++it) {
                const auto current=it.fragment();
                if(!current.isValid()||!current.charFormat().isImageFormat()) continue;
                const QUrl url(current.charFormat().toImageFormat().name());
                if(safeDocument()->isCopyRestricted(url))
                    protectedRanges.push_back({current.position(),current.length()});
            }
        }
        for(auto it=protectedRanges.crbegin();it!=protectedRanges.crend();++it) {
            QTextCursor remove(&copy);
            remove.setPosition(it->position);
            remove.setPosition(it->position+it->length,QTextCursor::KeepAnchor);
            remove.removeSelectedText();
        }
        auto *mime=new QMimeData;
        auto html=copy.toHtml();
        // Defensive: even an unresolved/unprotected image must not expose the
        // viewer's opaque handle outside this process.
        html.remove(QRegularExpression(QStringLiteral("<img[^>]*atok-image:[^>]*>"),
                                       QRegularExpression::CaseInsensitiveOption));
        mime->setHtml(html);
        mime->setText(copy.toPlainText());
        return mime;
    }
private:
    ContextMenuHandler contextMenuHandler_;
};

// A menu-shaped child widget, not a QMenu and not a Qt::Popup window. It is
// rendered inside the passive viewer so showing/hiding it cannot activate the
// helper or steal keyboard focus from the application being typed into.
class ViewerCopyMenu final : public QFrame {
public:
    explicit ViewerCopyMenu(QWidget *parent=nullptr):QFrame(parent) {
        setObjectName(QStringLiteral("detailCopyMenu"));
        setFrameShape(QFrame::StyledPanel);
        setFrameShadow(QFrame::Raised);
        setAutoFillBackground(true);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_ShowWithoutActivating,true);
        auto *layout=new QVBoxLayout(this);
        layout->setContentsMargins(2,2,2,2);
        layout->setSpacing(0);
        copy_=new QPushButton(QStringLiteral("コピー"),this);
        copy_->setObjectName(QStringLiteral("detailCopyMenuItem"));
        copy_->setFocusPolicy(Qt::NoFocus);
        copy_->setAutoDefault(false);
        copy_->setDefault(false);
        copy_->setFlat(true);
        layout->addWidget(copy_);
        confirm_=new QPushButton(QStringLiteral("確定"),this);
        confirm_->setObjectName(QStringLiteral("detailConfirmMenuItem"));
        confirm_->setFocusPolicy(Qt::NoFocus);
        confirm_->setAutoDefault(false);
        confirm_->setDefault(false);
        confirm_->setFlat(true);
        layout->addWidget(confirm_);
        confirm_->hide();
        hide();
    }
    QPushButton *item() const { return copy_; }
    QPushButton *confirmItem() const { return confirm_; }
private:
    QPushButton *copy_=nullptr;
    QPushButton *confirm_=nullptr;
};

class FrameReader {
public:
    using Handler = std::function<bool(const QJsonObject &)>;
    explicit FrameReader(Handler handler) : handler_(std::move(handler)) {}

    // Every call consumes only the supplied bounded chunk. false is terminal.
    bool feed(const QByteArray &chunk) {
        if (failed_ || eof_ || chunk.size() > 65536 || pending_.size() + chunk.size() > 262148) return fail();
        pending_.append(chunk);
        while (pending_.size() >= 4) {
            const auto *p=reinterpret_cast<const unsigned char *>(pending_.constData());
            const std::uint32_t length=(std::uint32_t(p[0])<<24)|(std::uint32_t(p[1])<<16)|(std::uint32_t(p[2])<<8)|p[3];
            if (length==0 || length>262144) return fail();
            if (pending_.size()<static_cast<int>(length+4)) break;
            const QByteArray payload=pending_.mid(4,static_cast<int>(length));
            pending_.remove(0,static_cast<int>(length+4));
            QJsonParseError error{};
            const auto document=QJsonDocument::fromJson(payload,&error);
            if (error.error!=QJsonParseError::NoError || !document.isObject() || !handler_(document.object())) return fail();
        }
        return true;
    }
    bool finish() { if (failed_ || eof_) return false; eof_=true; if (!pending_.isEmpty()) return fail(); return true; }
    bool failed() const { return failed_; }
private:
    bool fail() { failed_=true; pending_.clear(); return false; }
    Handler handler_;
    QByteArray pending_;
    bool failed_=false;
    bool eof_=false;
};

// Nonblocking, bounded back-channel for viewer->engine navigation requests.
// It writes only to the duplex helper socket duplicated onto stdin; the
// process stdout is never used because fixtures use it for diagnostics.
class ReverseWriter {
public:
    explicit ReverseWriter(int fd) : fd_(fd) {
        const int flags=::fcntl(fd_,F_GETFL,0);
        if(flags>=0) (void)::fcntl(fd_,F_SETFL,flags|O_NONBLOCK);
        notifier_=new QSocketNotifier(fd_,QSocketNotifier::Write,qApp);
        notifier_->setEnabled(false);
        QObject::connect(notifier_,&QSocketNotifier::activated,notifier_,[this]{ flush(); });
    }
    ~ReverseWriter() { delete notifier_; }
    bool send(const QJsonObject &object) {
        const auto payload=QJsonDocument(object).toJson(QJsonDocument::Compact);
        if(payload.isEmpty() || payload.size()>262144) return false;
        const auto length=static_cast<std::uint32_t>(payload.size());
        if(pending_.size()+payload.size()+4>262144) return false;
        char header[4]={char(length>>24),char(length>>16),char(length>>8),char(length)};
        pending_.append(header,4);
        pending_.append(payload);
        return flush();
    }
private:
    bool flush() {
        std::size_t budget=65536;
        while(fd_>=0 && !pending_.isEmpty() && budget) {
            const auto chunk=std::min<int>(pending_.size(),static_cast<int>(budget));
            const auto n=::send(fd_,pending_.constData(),static_cast<std::size_t>(chunk),MSG_NOSIGNAL);
            if(n<0 && errno==EINTR) continue;
            if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) { notifier_->setEnabled(true); return true; }
            if(n<=0) { pending_.clear(); notifier_->setEnabled(false); return false; }
            pending_.remove(0,static_cast<int>(n)); budget-=static_cast<std::size_t>(n);
        }
        notifier_->setEnabled(!pending_.isEmpty());
        return true;
    }
    int fd_=-1;
    QByteArray pending_;
    QSocketNotifier *notifier_=nullptr;
};

struct DecodedImage { QImage image; bool copyRestricted=false; };
namespace {
int detailGroupIndexForViewerSlot(int sourceSlot,const std::vector<QString> &viewerIds,
                                  const std::vector<QString> &detailIds) {
    if(sourceSlot<0 || static_cast<std::size_t>(sourceSlot)>=viewerIds.size()) return -1;
    std::size_t groupIndex=0;
    for(int i=0;i<sourceSlot;++i) {
        if(std::find(detailIds.begin(),detailIds.end(),
                     viewerIds[static_cast<std::size_t>(i)])!=detailIds.end())
            ++groupIndex;
    }
    if(groupIndex>=detailIds.size() ||
       detailIds[groupIndex]!=viewerIds[static_cast<std::size_t>(sourceSlot)]) return -1;
    return static_cast<int>(groupIndex);
}

class CompactTabBar final : public QTabBar {
public:
    using QTabBar::QTabBar;
    void setFullTitles(const QStringList &titles) { fullTitles_=titles; updateLabels(); }
    QSize tabSizeHint(int index) const override {
        auto hint=QTabBar::tabSizeHint(index);
        const int n=count();
        if(n>0) hint.setWidth(std::max(1,width()/n));
        return hint;
    }
protected:
    void resizeEvent(QResizeEvent *event) override {
        QTabBar::resizeEvent(event);
        updateLabels();
    }
private:
    void updateLabels() {
        if(fullTitles_.size()!=count() || count()==0) return;
        const int available=std::max(0,width()/count());
        const QFontMetrics metrics(font());
        for(int i=0;i<count();++i) {
            const auto &title=fullTitles_[i];
            QString shown=title;
            if(metrics.horizontalAdvance(title)>available) {
                shown.clear();
                for(int units=1;units<=title.size();++units) {
                    if(units<title.size() && title[units-1].isHighSurrogate() && title[units].isLowSurrogate()) continue;
                    const auto prefix=title.left(units);
                    if(metrics.horizontalAdvance(prefix)<=available) shown=prefix;
                    else break;
                }
                if(shown.isEmpty() && !title.isEmpty()) {
                    const int firstUnits=title.front().isHighSurrogate() && title.size()>1 && title[1].isLowSurrogate()?2:1;
                    shown=title.left(firstUnits);
                }
            }
            setTabText(i,shown);
        }
    }
    QStringList fullTitles_;
};
std::string plainHtml(const QString &text) {
    return "<div style=\"white-space: pre-wrap\">"+text.toHtmlEscaped().toUtf8().toStdString()+"</div>";
}
struct RenderedEntry { QString html; std::vector<atok::detail::Link> links; std::vector<atok::detail::Image> images; std::vector<atok::detail::CopyRegion> copyRegions; std::vector<atok::detail::Sound> sounds; };
QVector<DecodedImage> decodeImages(const std::vector<atok::detail::Image> &images) {
    QVector<DecodedImage> result;
    if(images.size()>65536) throw std::invalid_argument("too many images");
    QImageReader::setAllocationLimit(64);
    std::uint64_t aggregate=0;
    for(const auto &entry:images) {
        DecodedImage decoded; decoded.copyRestricted=entry.copyRestricted;
        if(entry.data.empty() || entry.data.size()>262144) { result.push_back(std::move(decoded)); continue; }
        QByteArray bytes(reinterpret_cast<const char *>(entry.data.data()),static_cast<qsizetype>(entry.data.size()));
        QBuffer buffer(&bytes); if(!buffer.open(QIODevice::ReadOnly)) { result.push_back(std::move(decoded)); continue; }
        QImageReader reader(&buffer,QByteArray::fromStdString(entry.format));
        const auto size=reader.size();
        if(!size.isValid() || size.width()<=0 || size.height()<=0 || size.width()>4096 || size.height()>4096 ||
           std::uint64_t(size.width())*std::uint64_t(size.height())>16*1024*1024) { result.push_back(std::move(decoded)); continue; }
        aggregate+=std::uint64_t(size.width())*std::uint64_t(size.height())*4;
        if(aggregate>64*1024*1024) { result.push_back(std::move(decoded)); continue; }
        decoded.image=reader.read();
        result.push_back(std::move(decoded));
    }
    return result;
}
// Render an ATOK electronic-dictionary body and rewrite the sequential
// placeholder anchors into opaque per-render handles. The handle carries the
// sender composition generation, a viewer-local render serial (so any earlier
// handle is invalidated after a navigation response that keeps the sender
// generation), the dictionary tab index and the link index.
RenderedEntry renderAtokEntry(const QString &body,const std::vector<atok::detail::MarkupResource> &resources,
                              std::uint64_t generation,std::uint64_t serial,std::size_t tabIndex) {
    auto rendered=atok::detail::renderMarkup(body.toUtf8().toStdString(),resources);
    const auto gen=std::to_string(generation),ser=std::to_string(serial),tab=std::to_string(tabIndex);
    for(std::size_t i=0;i<rendered.links.size();++i) {
        const auto old="href=\"atok-link:"+std::to_string(i+1)+"\"";
        const auto replacement="href=\"atok-link:"+gen+"-"+ser+"-"+tab+"-"+std::to_string(i+1)+"\"";
        const auto pos=rendered.html.find(old);
        if(pos!=std::string::npos) rendered.html.replace(pos,old.size(),replacement);
    }
    for(std::size_t i=0;i<rendered.images.size();++i) {
        const auto old="src=\"atok-image:"+std::to_string(i+1)+"\"";
        const auto replacement="src=\"atok-image:"+gen+"-"+ser+"-"+tab+"-"+std::to_string(i+1)+"\"";
        const auto pos=rendered.html.find(old);
        if(pos!=std::string::npos) rendered.html.replace(pos,old.size(),replacement);
    }
    for(const auto &region:rendered.copyRegions) {
        const auto old="atok-copy:"+region.marker.substr(std::string("atok-copy:").size());
        const auto replacement="atok-copy:"+gen+"-"+ser+"-"+tab+"-"+region.marker.substr(std::string("atok-copy:").size());
        std::size_t pos=0;
        while((pos=rendered.html.find(old,pos))!=std::string::npos) { rendered.html.replace(pos,old.size(),replacement); pos+=replacement.size(); }
    }
    RenderedEntry out;
    out.html=QString::fromUtf8(rendered.html.data(),static_cast<qsizetype>(rendered.html.size()));
    out.links=std::move(rendered.links);
    out.images=std::move(rendered.images);
    out.copyRegions=std::move(rendered.copyRegions);
    out.sounds=std::move(rendered.sounds);
    return out;
}
void replaceBrokenImageTags(QString &html,const QVector<DecodedImage> &images,std::uint64_t generation,
                            std::uint64_t serial,std::size_t tabIndex) {
    for(qsizetype i=0;i<images.size();++i) {
        if(!images[i].image.isNull()) continue;
        const auto source=QStringLiteral("src=\"atok-image:%1-%2-%3-%4\"")
            .arg(static_cast<qulonglong>(generation)).arg(static_cast<qulonglong>(serial))
            .arg(static_cast<qulonglong>(tabIndex)).arg(static_cast<qulonglong>(i+1));
        const auto pos=html.indexOf(source);
        if(pos<0) continue;
        const auto start=html.lastIndexOf(QStringLiteral("<img "),pos);
        const auto end=html.indexOf(QLatin1Char('>'),pos);
        if(start<0||end<0) continue;
        const auto altKey=QStringLiteral("alt=\"");
        const auto altPos=html.indexOf(altKey,pos);
        QString fallback;
        if(altPos>=0&&altPos<end) {
            const auto valueStart=altPos+altKey.size();
            const auto valueEnd=html.indexOf(QLatin1Char('"'),valueStart);
            if(valueEnd>=0&&valueEnd<end) fallback=html.mid(valueStart,valueEnd-valueStart);
        }
        html.replace(start,end-start+1,QStringLiteral("<span>")+fallback+
            QStringLiteral(" [unsupported: IMG]</span>"));
    }
}

bool canonicalElectronicId(const QString &id)
{
    const QString prefix=QStringLiteral("electronic:");
    if(!id.startsWith(prefix)) return false;
    const auto suffix=id.mid(prefix.size());
    if(suffix.isEmpty()) return false;
    bool ok=false;
    const auto value=suffix.toUInt(&ok);
    return ok && QString::number(value)==suffix;
}

}

class Viewer final : public QWidget {
public:
#if defined(ATOK_DETAIL_VIEWER_TESTING) && ATOK_DETAIL_VIEWER_TESTING
    void testConfigureFirstShow(std::function<bool()> applyPlacement, int timeoutMs) {
        testPlacementApply_=std::move(applyPlacement);
        firstShowTimeoutMs_=std::max(1,timeoutMs);
        if(firstShowTimer_) firstShowTimer_->setInterval(firstShowTimeoutMs_);
    }
    void testNotifyFirstShowPlacement() { refreshAndReleaseFirstShow(); }
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
    void testStartPlacementReceiver() { testNoPlacementScript_=true; startPlacementReceiver(); }
    bool testPlacementReceiverStarted() const { return placementController_ && placementController_->started(); }
    // Drive the real placement-update path without a compositor. The test
    // supplies the decision that would normally come from the KWin lease.
    void testConfigureLayerPlacement(std::function<atok::detail::PlacementDecision()> decision) {
        testPlacementDecision_=std::move(decision);
        layerShell_=true;
        backend_=atok::detail::LayerShellSurface::Backend::Layer;
    }
    bool testUpdatePlacement() { return updateAdjacentPlacement(); }
    bool testAdjacentApplied() const { return surface_.adjacentApplied(); }
#endif
#endif
    // The external opener handles validated user-clicked http/https anchors.
    // The navigation handler receives a structured `navigate` request when the
    // user clicks an internal electronic-dictionary anchor (an A href inside
    // the ATOK markup). Returns false when the handler declines the request.
    using NavigationHandler = std::function<bool(const QJsonObject &)>;
    using InsertHandler = std::function<bool(const QJsonObject &)>;
    explicit Viewer(std::function<bool(const QUrl &)> externalOpener = {},
                    NavigationHandler navigationHandler = {},
                    QString audioExecutable = QStringLiteral("/usr/bin/ffplay"),
                    QString pane = QString())
        : audioPlayer_(std::move(audioExecutable)), externalOpener_(std::move(externalOpener)),
          navigationHandler_(std::move(navigationHandler)) {
        placementPane_=std::move(pane);
        if (!externalOpener_) externalOpener_=[](const QUrl &url) { return QDesktopServices::openUrl(url); };
        traceEnabled_=atok::diagnosticTraceFlags(std::getenv("ATOK_FCITX_TRACE_DETAIL"),nullptr).detail;
        setWindowTitle(QStringLiteral("ATOK 同音語用例"));
        resize(400,440);
        setMinimumSize(180,220);
        setWindowFlag(Qt::Tool,true);
        setWindowFlag(Qt::WindowDoesNotAcceptFocus,true);
        setAttribute(Qt::WA_ShowWithoutActivating,true);
        setFocusPolicy(Qt::NoFocus);
        auto *layout=new QVBoxLayout(this);
        heading_=new QLabel(this); kind_=new QLabel(this);
        for (auto *label : {heading_,kind_}) { label->setTextFormat(Qt::PlainText); label->setFocusPolicy(Qt::NoFocus); }
        auto headingFont=heading_->font();
        headingFont.setBold(true);
        heading_->setFont(headingFont);
        heading_->setWordWrap(true); kind_->setWordWrap(true);
        heading_->setMinimumWidth(0); kind_->setMinimumWidth(0);
        tabs_=new CompactTabBar(this);
        tabs_->setFocusPolicy(Qt::NoFocus);
        tabs_->setUsesScrollButtons(false);
        tabs_->setExpanding(true);
        tabs_->setElideMode(Qt::ElideRight);
        tabs_->setStyleSheet(QStringLiteral("QTabBar::tab { padding: 0px; margin: 0px; min-width: 0px; }"));
        tabs_->setMinimumWidth(0);
        text_=new SafeBrowser(this); text_->setFocusPolicy(Qt::NoFocus);
        text_->setOpenLinks(false); text_->setOpenExternalLinks(false);
        text_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
        layout->addWidget(kind_); layout->addWidget(heading_); layout->addWidget(tabs_); layout->addWidget(text_);
        // The copy affordance lives inside this window as an ordinary child
        // widget. No QMenu and no Qt::Popup window is created, so neither the
        // menu nor its item can take focus from the input application.
        copyMenu_=new ViewerCopyMenu(this);
        connect(copyMenu_->item(),&QPushButton::clicked,this,[this]{ copySelectedText(); });
        connect(copyMenu_->confirmItem(),&QPushButton::clicked,this,[this]{ confirmSelectedText(); });
        static_cast<SafeBrowser *>(text_)->setContextMenuHandler([this](const QPoint &viewerPosition){
            if(viewerPosition.isNull()) hideCopyMenu(); else showCopyMenu(viewerPosition);
        });
        if(auto *application=QCoreApplication::instance()) application->installEventFilter(this);
        connect(text_,&QTextBrowser::anchorClicked,this,[this](const QUrl &url){
            if(url.scheme()==QStringLiteral("atok-sound")) { playSoundLink(url); return; }
            openRenderedLink(url);
        });
        connect(tabs_,&QTabBar::currentChanged,this,[this](int index){
            hideCopyMenu();
            // A notification-driven selection must not abandon an in-flight
            // traversal or stop its audio; only a real user tab change does.
            if(pendingNavigation_ && !selectingTab_) { pendingNavigation_=false; disarmNavigationTimeout(); cancelNavigationAudio(); }
            if(index>=0 && static_cast<std::size_t>(index)<contents_.size()) {
                setTabContent(static_cast<std::size_t>(index));
                if(displayTargetKind_==QStringLiteral("span") && !applyingDisplay_ &&
                   static_cast<std::size_t>(index)<tabPageTokens_.size() &&
                   tabPageTokens_[static_cast<std::size_t>(index)].startsWith(QStringLiteral("span-page-")) &&
                   static_cast<std::size_t>(index)<tabPageRevisions_.size() &&
                    (ids_[static_cast<std::size_t>(index)].startsWith(QStringLiteral("span-only:")) ||
                     canonicalElectronicId(ids_[static_cast<std::size_t>(index)])))
                    sendPageApplied(tabPageTokens_[static_cast<std::size_t>(index)],
                        tabPageRevisions_[static_cast<std::size_t>(index)],
                        ids_[static_cast<std::size_t>(index)],{});
                if(index<fullTitles_.size()) {
                    setWindowTitle(fullTitles_[static_cast<std::size_t>(index)]);
                    kind_->setText(fullTitles_[static_cast<std::size_t>(index)]);
                }
            }
        });
        configureBackend();
        firstShowClock_.start();
        firstShowTimer_=new QTimer(this);
        firstShowTimer_->setSingleShot(true);
        firstShowTimer_->setTimerType(Qt::PreciseTimer);
        connect(firstShowTimer_,&QTimer::timeout,this,[this]{ refreshAndReleaseFirstShow(); });
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        updateAdjacentPlacement();
#endif
        hide();
    }
    explicit Viewer(QString audioExecutable) : Viewer({}, {}, std::move(audioExecutable)) {}
    ~Viewer() override {
        if(auto *application=QCoreApplication::instance()) application->removeEventFilter(this);
    }

    // Installed only by the production helper entry point. Unit and capture
    // harnesses inject their own handler (or none), keeping the navigation
    // feature optional and fail-graceful.
    void setNavigationHandler(NavigationHandler handler) { navigationHandler_=std::move(handler); }
    void setInsertHandler(InsertHandler handler) { insertHandler_=std::move(handler); }
    void setPlacementPane(QString pane) { placementPane_=std::move(pane); }
    void stopAudio() { audioPlayer_.stop(); audioChunks_.clear(); audioReservedBytes_=0; }
    void hide() {
        cancelFirstShow();
        hideCopyMenu();
        QWidget::hide();
    }

    bool message(const QJsonObject &o) {
        atok::detail::DetailMessage parsed;
        if(!atok::detail::parseDetailMessage(o,parsed)) return rejectMessage();
        bool accepted=false;
        switch(parsed.action) {
        case atok::detail::MessageAction::Hide:
            accepted=applyHide(parsed);
            break;
        case atok::detail::MessageAction::StopAudio:
            accepted=applyStopAudio(parsed);
            break;
        case atok::detail::MessageAction::AudioChunk:
            accepted=applyAudioChunk(o,parsed);
            break;
        case atok::detail::MessageAction::Next:
            accepted=applyNext(parsed);
            break;
        case atok::detail::MessageAction::Select:
            accepted=applySelect(parsed);
            break;
        case atok::detail::MessageAction::Navigation:
            accepted=navigationResult(o);
            break;
        case atok::detail::MessageAction::Display: {
            PreparedDisplay prepared;
            if(!prepareDisplay(parsed,prepared)) return rejectMessage();
            accepted=applyDisplay(parsed,std::move(prepared));
            break;
        }
        }
        return accepted ? true : rejectMessage();
    }
private:
    bool isViewerWindowObject(QObject *object) {
        auto *handle=windowHandle();
        if(!handle) return false;
        static const char propertyName[]="_atokx3ViewerIdentity";
        const QVariant owner=QVariant::fromValue<QObject *>(this);
        if(handle->property(propertyName).value<QObject *>()!=this)
            handle->setProperty(propertyName,owner);
        if(object==handle) return true;
        auto *window=qobject_cast<QWindow *>(object);
        return window && window->property(propertyName).value<QObject *>()==this;
    }
    void hideCopyMenu() { copyMenuPressPending_=false; if(copyMenu_) copyMenu_->hide(); }
    // The menu never builds or replaces MIME data itself. The browser's
    // existing copy() route keeps KWIC substitutions, copycontrol image
    // filtering and opaque handle stripping exactly as before.
    void copySelectedText() {
        if(text_ && text_->textCursor().hasSelection()) text_->copy();
        hideCopyMenu();
    }
    bool insertAllowed() const {
        if(tabs_->currentIndex()<0 ||
           static_cast<std::size_t>(tabs_->currentIndex())>=ids_.size()) return false;
        const auto &activeId=ids_[static_cast<std::size_t>(tabs_->currentIndex())];
        const bool spanOnly=QRegularExpression(QStringLiteral("^span-only:[0-9]$"))
            .match(activeId).hasMatch();
        return insertCapability_ && bool(insertHandler_) && text_ &&
            text_->textCursor().hasSelection() &&
            (displayTargetKind_==QStringLiteral("candidate") ||
             displayTargetKind_==QStringLiteral("span")) &&
            (canonicalElectronicId(activeId) || spanOnly);
    }
    bool safeSelectionText(QString &result) const {
        auto *browser=static_cast<SafeBrowser *>(text_);
        if(!browser || !browser->textCursor().hasSelection()) return false;
        std::unique_ptr<QMimeData> mime(browser->selectionMimeData());
        if(!mime) return false;
        result=mime->text();
        if(result.isEmpty() || result.size()>4096 || result.toUtf8().size()>16384) return false;
        for(qsizetype i=0;i<result.size();++i) {
            const auto c=result.at(i).unicode();
            if(c<=0x1f || (c>=0x7f && c<=0x9f)) return false;
            if(QChar::isHighSurrogate(c)) {
                if(i+1>=result.size() || !QChar::isLowSurrogate(result.at(i+1).unicode())) return false;
                ++i;
            } else if(QChar::isLowSurrogate(c)) return false;
        }
        return true;
    }
    void confirmSelectedText() {
        QString selected;
        if(insertAllowed() && insertSerial_!=std::numeric_limits<std::uint64_t>::max() &&
           safeSelectionText(selected)) {
            ++insertSerial_;
            const int viewerTab=tabs_->currentIndex();
            const auto activeId=ids_[static_cast<std::size_t>(viewerTab)];
            // The engine validates activeTab against the detail producer's
            // dictionary list, which never contains the explanation group.
            // Explanation tabs are composed ahead of detail, so the composed
            // viewer slot must be translated back to the detail-group index.
            // A legacy unscoped display keeps the plain slot unchanged.
            int activeTab=viewerTab;
            if(!detailTabs_.ids.empty()) {
                const int groupIndex=detailGroupIndexForViewerSlot(viewerTab,ids_,detailTabs_.ids);
                if(groupIndex>=0) activeTab=groupIndex;
            }
            const QJsonObject identity{{"session",displaySession_},{"contextGeneration",displayContext_},
                {"compositionGeneration",displayGeneration_},{"ordinal",displayOrdinal_},
                {"activeTab",activeTab},
                {"dictionaryId",activeId},{"targetKind",displayTargetKind_}};
            const QJsonObject action{{"version",1},{"action",QStringLiteral("insert")},
                {"token",displayToken_},{"requestToken",QStringLiteral("%1-insert-%2")
                    .arg(displayToken_)
                    .arg(static_cast<qulonglong>(insertSerial_))},
                {"identity",identity},{"text",selected}};
            (void)insertHandler_(action);
        }
        hideCopyMenu();
    }
    void showCopyMenu(const QPoint &viewerPosition) {
        if(!copyMenu_ || !text_ || !text_->textCursor().hasSelection()) { hideCopyMenu(); return; }
        const QRect area=rect().adjusted(2,2,-2,-2);
        if(area.width()<=0 || area.height()<=0) { hideCopyMenu(); return; }
        copyMenu_->confirmItem()->setVisible(insertAllowed());
        copyMenu_->adjustSize();
        const QSize size=copyMenu_->size().boundedTo(area.size());
        copyMenu_->resize(size);
        QPoint position=viewerPosition;
        position.setX(std::clamp(position.x(),area.left(),area.left()+area.width()-size.width()));
        position.setY(std::clamp(position.y(),area.top(),area.top()+area.height()-size.height()));
        copyMenu_->move(position);
        copyMenu_->show();
    }
    // Dismiss the menu on a press or wheel outside it. The right press on the
    // browser runs before contextMenuEvent, so a repeated right-click first
    // closes the old instance and then reopens the same child at the new
    // position. No focus or activation state is touched.
    bool eventFilter(QObject *watched,QEvent *event) override {
        if(copyMenu_ && copyMenu_->isVisible() &&
           (event->type()==QEvent::MouseButtonPress || event->type()==QEvent::MouseButtonRelease)) {
            auto *widget=qobject_cast<QWidget *>(watched);
            const bool windowLevel=isViewerWindowObject(watched);
            // The application-wide filter also sees events for unrelated
            // non-widget objects. Only this viewer's QWindow has coordinates
            // that can be interpreted in the viewer's local space.
            if(!widget && !windowLevel) {
                if(event->type()==QEvent::MouseButtonRelease) copyMenuPressPending_=false;
                return QWidget::eventFilter(watched,event);
            }
            auto *mouse=static_cast<QMouseEvent *>(event);
            const bool viewerChild=widget && widget!=copyMenu_ &&
                !copyMenu_->isAncestorOf(widget) && widget!=this && isAncestorOf(widget);
            const bool localTarget=windowLevel || viewerChild;
            const QPoint position=windowLevel ? mouse->position().toPoint()
                : viewerChild ? widget->mapTo(this,mouse->position().toPoint()) : QPoint();
            if(event->type()==QEvent::MouseButtonRelease && copyMenuPressPending_) {
                copyMenuPressPending_=false;
                if(localTarget && mouse->button()==Qt::LeftButton &&
                   copyMenu_->geometry().contains(position)) {
                    const QPoint local=position-copyMenu_->pos();
                    if(copyMenu_->confirmItem()->isVisible() &&
                       copyMenu_->confirmItem()->geometry().contains(local))
                        confirmSelectedText();
                    else if(copyMenu_->item()->geometry().contains(local))
                        copySelectedText();
                    return true;
                }
            }
            if(event->type()==QEvent::MouseButtonPress && localTarget &&
               mouse->button()==Qt::LeftButton) {
                // Passive surfaces may first deliver the event to their
                // QWidgetWindow rather than the child under the pointer.
                // The former already uses viewer coordinates; child events
                // are translated without relying on globalPos().
                if(copyMenu_->geometry().contains(position)) {
                    copyMenuPressPending_=true;
                    return true;
                }
            }
            if(event->type()==QEvent::MouseButtonPress &&
               (windowLevel || !widget || (widget!=copyMenu_ && !copyMenu_->isAncestorOf(widget))))
                hideCopyMenu();
        } else if(copyMenu_ && copyMenu_->isVisible() && event->type()==QEvent::Wheel) {
            auto *widget=qobject_cast<QWidget *>(watched);
            const bool windowLevel=isViewerWindowObject(watched);
            const bool viewerChild=widget && widget!=copyMenu_ &&
                !copyMenu_->isAncestorOf(widget) && widget!=this && isAncestorOf(widget);
            const bool viewerSelf=widget==this;
            const bool localTarget=windowLevel || viewerChild || viewerSelf;
            const auto *wheel=static_cast<QWheelEvent *>(event);
            const QPoint position=(windowLevel || viewerSelf) ? wheel->position().toPoint()
                : viewerChild ? widget->mapTo(this,wheel->position().toPoint()) : QPoint();
            if(localTarget) {
                if(!copyMenu_->geometry().contains(position)) hideCopyMenu();
            } else if(widget && widget!=copyMenu_ && !copyMenu_->isAncestorOf(widget)) {
                hideCopyMenu();
            }
        }
        return QWidget::eventFilter(watched,event);
    }
    // A rejected frame has no partial effect: stop the producer's audio and
    // close the window before reporting failure.
    bool rejectMessage() {
        audioPlayer_.stop();
        audioChunks_.clear();
        audioReservedBytes_=0;
        hide();
        return false;
    }
    bool applyHide(const atok::detail::DetailMessage &message) {
        const auto &identity=message.identity;
        if(message.scoped) {
            if((message.scope=="explain" && (identity.dictionaryId!=QStringLiteral("explain") ||
                                              identity.targetKind!=QStringLiteral("explain"))) ||
               (message.scope=="detail" && (identity.dictionaryId==QStringLiteral("explain") ||
                                             identity.targetKind==QStringLiteral("explain")))) return true;
            if (identity.contextGeneration<contextGeneration_ ||
                ((identity.session!=contextSession_ || identity.contextGeneration!=contextGeneration_) &&
                 !(contextGeneration_<0 && identity.session==displaySession_ &&
                   identity.contextGeneration==displayContext_))) return true;
            if(contextGeneration_<0) {
                contextSession_=identity.session;
                contextGeneration_=identity.contextGeneration;
            }
            double &last=message.scope=="explain" ? explainGeneration_ : detailGeneration_;
            double &dead=message.scope=="explain" ? explainTombstone_ : detailTombstone_;
            // A hide belongs to its own producer's generation stream.
            // In particular, do not let an older hide erase a newer
            // snapshot (or compare an explanation to the detail stream).
            if(identity.compositionGeneration<last) return true;
            last=std::max(last,identity.compositionGeneration);
            dead=std::max(dead,identity.compositionGeneration);
            if(message.scope=="detail") {
                audioPlayer_.stop();
                audioChunks_.clear(); audioReservedBytes_=0;
                pendingNavigation_=false;
                disarmNavigationTimeout();
                cancelNavigationAudio();
                spanApplyAckNegotiated_=false;
                // A detail snapshot may contain several tabs (for example
                // homonym plus electronic dictionaries). Remove the whole
                // scope, not just its identity tab, while leaving explain
                // tabs and their selected content intact.
                const auto ids=detailTabs_.ids;
                detailTabs_={};
                {
                    QScopedValueRollback<bool> suppressTabReceipts(applyingDisplay_,true);
                    for(auto it=ids.crbegin();it!=ids.crend();++it) clearScopedTab(*it);
                }
                return true;
            }
            // Remove only the explanation group's tabs. The detail group
            // may have advanced independently since this explanation.
            const auto explanation=std::find(ids_.begin(),ids_.end(),QStringLiteral("explain"));
            if (explanation==ids_.end()) return true;
            const auto index=static_cast<std::size_t>(explanation-ids_.begin());
            if (index>=contents_.size() || index>=static_cast<std::size_t>(fullTitles_.size()) || index>=tabRevisions_.size() ||
                index>=sounds_.size() || index>=links_.size() || index>=images_.size() || index>=copyRegions_.size()) return true;
            {
                QScopedValueRollback<bool> suppressTraversalCancel(selectingTab_,true);
                QScopedValueRollback<bool> suppressTabReceipts(applyingDisplay_,true);
                ids_.erase(ids_.begin()+static_cast<std::ptrdiff_t>(index));
                explainTabs_={};
                contents_.erase(contents_.begin()+static_cast<std::ptrdiff_t>(index));
                fullTitles_.removeAt(static_cast<qsizetype>(index));
                tabRevisions_.erase(tabRevisions_.begin()+static_cast<std::ptrdiff_t>(index));
                if(index<tabPageTokens_.size())
                    tabPageTokens_.erase(tabPageTokens_.begin()+static_cast<std::ptrdiff_t>(index));
                if(index<tabPageRevisions_.size())
                    tabPageRevisions_.erase(tabPageRevisions_.begin()+static_cast<std::ptrdiff_t>(index));
                sounds_.erase(sounds_.begin()+static_cast<std::ptrdiff_t>(index));
                links_.erase(links_.begin()+static_cast<std::ptrdiff_t>(index));
                images_.erase(images_.begin()+static_cast<std::ptrdiff_t>(index));
                copyRegions_.erase(copyRegions_.begin()+static_cast<std::ptrdiff_t>(index));
                tabs_->removeTab(static_cast<int>(index));
                tabs_->setVisible(ids_.size()>1);
                if (ids_.empty()) { hide(); return true; }
                const int selected=std::clamp(tabs_->currentIndex(),0,tabs_->count()-1);
                tabs_->setCurrentIndex(selected);
                kind_->setText(fullTitles_[selected]);
                setWindowTitle(fullTitles_[selected]);
                setTabContent(static_cast<std::size_t>(selected));
            }
            return true;
        }
        if (identity.compositionGeneration>=generation_) {
            generation_=std::max(generation_,identity.compositionGeneration);
            // A close boundary invalidates any outstanding traversal so a
            // late navigation response cannot resurrect the window.
            pendingNavigation_=false;
            disarmNavigationTimeout();
            clearMiss();
            audioPlayer_.stop(); audioChunks_.clear(); audioReservedBytes_=0;
            traceIdentity("hide","action",identity.session,identity.contextGeneration,
                          identity.compositionGeneration,identity.ordinal,isVisible()?1:0,0);
            hide();
        }
        return true;
    }
    bool applyStopAudio(const atok::detail::DetailMessage &message) {
        const auto &identity=message.identity;
        if(identity.session==displaySession_ && identity.contextGeneration==displayContext_ &&
           identity.compositionGeneration==displayGeneration_ &&
           identity.ordinal==displayOrdinal_ && identity.dictionaryId==displayDictionary_ &&
           identity.targetKind==displayTargetKind_) {
            audioPlayer_.stop();
            for(auto it=audioChunks_.begin();it!=audioChunks_.end();) {
                if(it->first.s==identity.session && it->first.c==identity.contextGeneration &&
                   it->first.g==identity.compositionGeneration && it->first.o==identity.ordinal &&
                   it->first.target==identity.targetKind &&
                   it->first.identityDictionary==identity.dictionaryId) {
                    audioReservedBytes_-=it->second.total;
                    it=audioChunks_.erase(it);
                } else ++it;
            }
        }
        return true;
    }
    bool applyAudioChunk(const QJsonObject &o,const atok::detail::DetailMessage &message) {
        return acceptAudioChunk(o,message);
    }
    bool applyNext(const atok::detail::DetailMessage &message) {
        const auto &identity=message.identity;
        if(identity.targetKind==QStringLiteral("explain")) return true;
        if(identity.session==displaySession_ && identity.contextGeneration==displayContext_ &&
           identity.compositionGeneration==displayGeneration_ &&
           identity.ordinal==displayOrdinal_ && identity.dictionaryId==displayDictionary_ &&
           identity.targetKind==displayTargetKind_ && isVisible() && tabs_->count()>0) {
            const bool scopedGroups=!detailTabs_.ids.empty() || !explainTabs_.ids.empty();
            if(scopedGroups) {
                // PAGE belongs to the detail producer; never wrap into the
                // independent explanation tab.
                if(detailTabs_.ids.empty()) return true;
                const int count=static_cast<int>(detailTabs_.ids.size());
                const int current=tabs_->currentIndex();
                const int first=static_cast<int>(explainTabs_.ids.size());
                const int detailCurrent=current>=first && current<first+count ? current-first : -1;
                tabs_->setCurrentIndex(first+(detailCurrent>=0 ? (detailCurrent+1)%count : 0));
            } else {
                tabs_->setCurrentIndex((tabs_->currentIndex()+1)%tabs_->count());
            }
        }
        return true;
    }
    bool applySelect(const atok::detail::DetailMessage &message) {
        const auto &identity=message.identity;
        if(message.scope==QStringLiteral("explain")) {
            if(message.family || !message.targetDictionaryId.isEmpty()) return false;
            if(identity.dictionaryId!=QStringLiteral("explain") || identity.targetKind!=QStringLiteral("explain") ||
               identity.ordinal!=0) return false;
            if(explainTabs_.ids.empty()) return true;
            if(contextGeneration_<0 || identity.contextGeneration<contextGeneration_ ||
               identity.session!=contextSession_ || identity.contextGeneration!=contextGeneration_ ||
               identity.compositionGeneration!=explainGeneration_ ||
               identity.compositionGeneration<=explainTombstone_) return true;
            const auto found=std::find(ids_.begin(),ids_.end(),QStringLiteral("explain"));
            if(found==ids_.end()) return true;
            selectTabWithoutTraversalCancel(static_cast<int>(found-ids_.begin()));
            return true;
        }
        if(identity.dictionaryId==QStringLiteral("explain") || identity.targetKind==QStringLiteral("explain")) return false;
        if(detailTabs_.ids.empty()) return true;
        // A select belongs to exactly the detail snapshot that is still
        // displayed. A stale generation/ordinal/identity is a safe no-op.
        if(contextGeneration_<0 || identity.contextGeneration<contextGeneration_ ||
           identity.session!=displaySession_ || identity.contextGeneration!=displayContext_ ||
           identity.compositionGeneration!=displayGeneration_ || identity.ordinal!=displayOrdinal_ ||
           identity.compositionGeneration<=detailTombstone_ || identity.dictionaryId!=displayDictionary_ ||
           identity.targetKind!=displayTargetKind_) return true;
        const auto index=detailSelectIndex(message.family,message.targetDictionaryId);
        if(index<0) return true;
        selectTabWithoutTraversalCancel(index);
        return true;
    }
    struct PreparedDisplay {
        QStringList names;
        std::vector<QString> ids;
        std::vector<QString> contents;
        std::vector<std::vector<atok::detail::Link>> links;
        std::vector<QVector<DecodedImage>> images;
        std::vector<std::vector<atok::detail::CopyRegion>> copyRegions;
        std::vector<std::vector<atok::detail::Sound>> sounds;
        std::vector<std::uint64_t> revisions;
        std::uint64_t nextRevision=0;
    };
    // Build every tab body, decoded image and sound before any viewer state is
    // touched. Failure leaves the previous snapshot and audio untouched.
    bool prepareDisplay(const atok::detail::DetailMessage &message,PreparedDisplay &out) {
        out={};
        const auto &identity=message.identity;
        auto nextRevision=renderSerial_;
        try {
            for(std::size_t index=0;index<message.dictionaries.size();++index) {
                const auto &dictionary=message.dictionaries[index];
                const auto revision=++nextRevision;
                std::string html;
                auto resources=dictionary.resources;
                for(const auto &entry:audioChunks_) {
                    const auto &assembly=entry.second;
                    if(assembly.identitySession==identity.session &&
                       assembly.identityContext==identity.contextGeneration &&
                       assembly.identityGeneration==identity.compositionGeneration &&
                       assembly.identityOrdinal==identity.ordinal &&
                       assembly.identityTarget==identity.targetKind &&
                       assembly.identityDictionary==identity.dictionaryId && assembly.requestToken.isEmpty() &&
                       assembly.dictionary==dictionary.id && assembly.token==message.token) {
                        bool attached=false;
                        if(assembly.data.size()==assembly.total) for(auto &resource:resources) {
                            if(resource.type==3 && resource.key==assembly.key && resource.format==assembly.format && resource.data.empty()) {
                                resource.data=assembly.data; attached=true; break;
                            }
                        }
                        if(!attached) return false;
                    }
                }
                QVector<DecodedImage> images;
                if(dictionary.hasSections) {
                    html.reserve(static_cast<std::size_t>(dictionary.body.size())*3+128);
                    bool first=true;
                    for(const auto &section:dictionary.sections) {
                        if(!first) html+="<hr>";
                        first=false;
                        html+="<div style=\"font-weight: bold; white-space: pre-wrap\">"+
                            section.heading.toHtmlEscaped().toUtf8().toStdString()+"</div>";
                        html+="<div style=\"white-space: pre-wrap\">"+
                            section.body.toHtmlEscaped().toUtf8().toStdString()+"</div>";
                    }
                }
                if(dictionary.format==QStringLiteral("explain")) {
                    for(const auto &line:dictionary.lines) {
                        if(!html.empty()) html+="<br>";
                        const char *style=line.type==2 ? "font-weight: bold;" :
                            line.type==3 ? "margin-left: 1em;" : line.type==4 ? "font-size: smaller;" : "";
                        html+="<div style=\"white-space: pre-wrap;"+std::string(style)+"\">";
                        for(qsizetype unit=0;unit<line.text.size();) {
                            qsizetype end=unit+1;
                            const bool pair=line.text[unit].isHighSurrogate() &&
                                end<line.text.size() && line.text[end].isLowSurrogate();
                            if(pair) ++end;
                            const bool underline=line.spans[unit]==QLatin1Char('1');
                            if(underline) html+="<span style=\"text-decoration: underline\">";
                            html+=line.text.mid(unit,end-unit).toHtmlEscaped().toUtf8().toStdString();
                            if(underline) html+="</span>";
                            unit=end;
                        }
                        html+="</div>";
                    }
                }
                if(!dictionary.hasSections && dictionary.format==QStringLiteral("plain"))
                    html=plainHtml(dictionary.body);
                std::vector<atok::detail::Link> renderedLinks;
                std::vector<atok::detail::CopyRegion> renderedCopyRegions;
                if(!dictionary.hasSections && dictionary.format==QStringLiteral("atok")) {
                    auto rendered=renderAtokEntry(dictionary.body,resources,
                        static_cast<std::uint64_t>(identity.compositionGeneration),revision,index);
                    images=decodeImages(rendered.images);
                    replaceBrokenImageTags(rendered.html,images,
                        static_cast<std::uint64_t>(identity.compositionGeneration),revision,index);
                    html=rendered.html.toUtf8().toStdString();
                    renderedLinks=std::move(rendered.links);
                    renderedCopyRegions=std::move(rendered.copyRegions);
                    out.sounds.push_back(std::move(rendered.sounds));
                } else out.sounds.emplace_back();
                out.ids.push_back(dictionary.id);
                out.names.append(dictionary.name);
                out.revisions.push_back(revision);
                out.contents.push_back(QString::fromUtf8(html.data(),static_cast<qsizetype>(html.size())));
                out.links.push_back(std::move(renderedLinks));
                out.images.push_back(std::move(images));
                out.copyRegions.push_back(std::move(renderedCopyRegions));
            }
        } catch (...) { return false; }
        out.nextRevision=nextRevision;
        return true;
    }
    // Apply a fully prepared display snapshot. Generation/tombstone checks,
    // display-state ownership and widget updates happen only here.
    bool applyDisplay(const atok::detail::DetailMessage &message,PreparedDisplay prepared) {
        const auto &identity=message.identity;
        const bool scoped=message.scoped;
        const bool staleContext=scoped && identity.contextGeneration<contextGeneration_;
        if(scoped) {
            if(staleContext) return true;
            if(identity.session!=contextSession_ || identity.contextGeneration!=contextGeneration_) {
                contextSession_=identity.session;
                contextGeneration_=identity.contextGeneration;
                detailGeneration_=explainGeneration_=detailTombstone_=explainTombstone_=0;
                clearContentForContext();
            }
            const double last=message.scope=="explain" ? explainGeneration_ : detailGeneration_;
            const double tomb=message.scope=="explain" ? explainTombstone_ : detailTombstone_;
            if(identity.compositionGeneration<=last || identity.compositionGeneration<=tomb) return true;
        }
        // A valid stale show is a successful no-op: keep current contents visible.
        if(!scoped && identity.compositionGeneration<=generation_) return true;
        if(!scoped || message.scope==QStringLiteral("detail")) audioPlayer_.stop();
        if(!scoped || message.scope==QStringLiteral("detail")) for(auto it=audioChunks_.begin();it!=audioChunks_.end();) {
            if(it->second.identitySession==identity.session &&
               it->second.identityContext==identity.contextGeneration &&
               it->second.identityGeneration==identity.compositionGeneration &&
               it->second.identityOrdinal==identity.ordinal &&
               it->second.identityTarget==identity.targetKind &&
               it->second.identityDictionary==identity.dictionaryId &&
               it->second.token==message.token) {
                if(std::find(prepared.ids.begin(),prepared.ids.end(),it->second.dictionary)==prepared.ids.end()) return false;
                audioReservedBytes_-=it->second.total;
                it=audioChunks_.erase(it);
                continue;
            }
            if(it->first.g!=identity.compositionGeneration || it->first.s!=identity.session ||
               it->first.c!=identity.contextGeneration || it->first.o!=identity.ordinal ||
               it->first.target!=identity.targetKind || it->first.identityDictionary!=identity.dictionaryId ||
               it->first.t!=message.token) {
                audioReservedBytes_-=it->second.total;
                it=audioChunks_.erase(it);
            } else ++it;
        }
        // In the experimental layer-shell build, a compositor without the
        // layer-shell global gets no window at all rather than a silent
        // xdg-toplevel that could take keyboard focus.
        if(backend_==atok::detail::LayerShellSurface::Backend::LayerUnavailable) {
            hide();
            traceIdentity("display","layer_unavailable",identity.session,identity.contextGeneration,
                          identity.compositionGeneration,identity.ordinal,0,0);
            return true;
        }
        const bool wasVisible=isVisible();
        // Scoped producers own independent tab groups. Replace just the
        // producer's snapshot, then compose detail before explanation. Keep
        // the legacy single-frame path untouched.
        const int previousTabIndex=tabs_->currentIndex();
        const auto previousExplainCount=explainTabs_.ids.size();
        const auto previousDetailCount=detailTabs_.ids.size();
        const auto selectedId = previousTabIndex >= 0 &&
            static_cast<std::size_t>(previousTabIndex) < ids_.size()
            ? ids_[static_cast<std::size_t>(previousTabIndex)] : QString();
        if(scoped) {
            ScopedTabs snapshot;
            snapshot.ids=prepared.ids; snapshot.titles=prepared.names;
            snapshot.contents=std::move(prepared.contents); snapshot.links=std::move(prepared.links);
            snapshot.images=std::move(prepared.images); snapshot.copyRegions=std::move(prepared.copyRegions);
            snapshot.sounds=std::move(prepared.sounds); snapshot.revisions=std::move(prepared.revisions);
            snapshot.heading=message.heading; snapshot.kind=message.kind;
            if(message.scope==QStringLiteral("detail")) {
                const bool ack=identity.targetKind==QStringLiteral("span") && message.applyAck;
                snapshot.pageTokens.reserve(snapshot.ids.size());
                snapshot.pageRevisions.reserve(snapshot.ids.size());
                for(const auto &id:snapshot.ids) {
                    snapshot.pageTokens.push_back(ack ? sourcePageToken(message.pageToken,id) : QString());
                    snapshot.pageRevisions.push_back(ack ? message.pageRevision : 0);
                }
                detailTabs_=std::move(snapshot);
            } else {
                snapshot.pageTokens.resize(snapshot.ids.size());
                snapshot.pageRevisions.resize(snapshot.ids.size(),0);
                explainTabs_=std::move(snapshot);
            }
            const auto &groups={explainTabs_,detailTabs_};
            ids_.clear(); fullTitles_.clear(); contents_.clear(); links_.clear(); images_.clear();
            copyRegions_.clear(); sounds_.clear(); tabRevisions_.clear();
            tabPageTokens_.clear(); tabPageRevisions_.clear();
            for(const auto &group:groups) {
                ids_.insert(ids_.end(),group.ids.begin(),group.ids.end());
                fullTitles_.append(group.titles);
                contents_.insert(contents_.end(),group.contents.begin(),group.contents.end());
                links_.insert(links_.end(),group.links.begin(),group.links.end());
                images_.insert(images_.end(),group.images.begin(),group.images.end());
                copyRegions_.insert(copyRegions_.end(),group.copyRegions.begin(),group.copyRegions.end());
                sounds_.insert(sounds_.end(),group.sounds.begin(),group.sounds.end());
                tabRevisions_.insert(tabRevisions_.end(),group.revisions.begin(),group.revisions.end());
                tabPageTokens_.insert(tabPageTokens_.end(),group.pageTokens.begin(),group.pageTokens.end());
                tabPageRevisions_.insert(tabPageRevisions_.end(),group.pageRevisions.begin(),group.pageRevisions.end());
            }
            prepared.names=fullTitles_;
        } else {
            detailTabs_={}; explainTabs_={};
        }
        // Commit only after the complete message validates and renders.
        if(!scoped) generation_=identity.compositionGeneration;
        else if(message.scope=="explain") explainGeneration_=identity.compositionGeneration;
        else {
            // The shared viewer still has one active detail traversal stream.
            // Explanation snapshots are independent and must not perturb it;
            // advancing detail invalidates its previous links/responses.
            generation_=identity.compositionGeneration;
            detailGeneration_=identity.compositionGeneration;
        }
        renderSerial_=prepared.nextRevision;
        if(!scoped) {
            tabRevisions_=std::move(prepared.revisions); contents_=std::move(prepared.contents);
            sounds_=std::move(prepared.sounds); links_=std::move(prepared.links); images_=std::move(prepared.images);
            copyRegions_=std::move(prepared.copyRegions); fullTitles_=prepared.names; ids_=prepared.ids;
            const bool ack=identity.targetKind==QStringLiteral("span") && message.applyAck;
            tabPageTokens_.clear(); tabPageRevisions_.clear();
            for(const auto &id:ids_) {
                tabPageTokens_.push_back(ack ? sourcePageToken(message.pageToken,id) : QString());
                tabPageRevisions_.push_back(ack ? message.pageRevision : 0);
            }
        }
        // Dictionary IDs may intentionally repeat when multiple presentation
        // slots resolve to the same provider. Preserve the active slot across
        // a scoped group rebuild instead of letting ID-based find() select
        // the first duplicate.
        int preservedSlot=-1;
        if(scoped && !message.forceSelectIdentity && previousTabIndex>=0) {
            if(message.scope=="explain") {
                if(static_cast<std::size_t>(previousTabIndex)<previousExplainCount) {
                    const auto slot=static_cast<std::size_t>(previousTabIndex);
                    if(slot<explainTabs_.ids.size() && explainTabs_.ids[slot]==selectedId)
                        preservedSlot=static_cast<int>(slot);
                } else if(static_cast<std::size_t>(previousTabIndex)<
                          previousExplainCount+previousDetailCount) {
                    const auto slot=static_cast<std::size_t>(previousTabIndex)-previousExplainCount;
                    if(slot<detailTabs_.ids.size() && detailTabs_.ids[slot]==selectedId)
                        preservedSlot=static_cast<int>(explainTabs_.ids.size()+slot);
                }
            } else if(static_cast<std::size_t>(previousTabIndex)<previousExplainCount) {
                const auto slot=static_cast<std::size_t>(previousTabIndex);
                if(slot<explainTabs_.ids.size() && explainTabs_.ids[slot]==selectedId)
                    preservedSlot=static_cast<int>(slot);
            } else if(static_cast<std::size_t>(previousTabIndex)<
                      previousExplainCount+previousDetailCount) {
                const auto slot=static_cast<std::size_t>(previousTabIndex)-previousExplainCount;
                if(slot<detailTabs_.ids.size() && detailTabs_.ids[slot]==selectedId)
                    preservedSlot=static_cast<int>(explainTabs_.ids.size()+slot);
            }
        }
        auto selected=std::find(ids_.begin(),ids_.end(),selectedId);
        const auto identityIndex=preservedSlot>=0 ? preservedSlot :
            (scoped && selected!=ids_.end() ? static_cast<int>(selected-ids_.begin()) :
            static_cast<int>(std::find(ids_.begin(),ids_.end(),identity.dictionaryId)-ids_.begin()));
        const auto selectedIndex = message.forceSelectIdentity
            ? static_cast<int>(std::find(ids_.begin(),ids_.end(),identity.dictionaryId)-ids_.begin())
            : identityIndex;
        {
            QScopedValueRollback<bool> suppressTraversalCancel(selectingTab_,true);
            QScopedValueRollback<bool> suppressTabReceipts(applyingDisplay_,true);
            while (tabs_->count()>0) tabs_->removeTab(tabs_->count()-1);
            for (const auto &name : prepared.names) {
                const int tab=tabs_->addTab(name);
                tabs_->setTabToolTip(tab,name);
            }
            static_cast<CompactTabBar *>(tabs_)->setFullTitles(prepared.names);
            tabs_->setCurrentIndex(selectedIndex);
        }
        tabs_->setVisible(prepared.names.size()>1);
        if(!scoped || message.scope==QStringLiteral("detail")) {
            displaySession_=identity.session; displayContext_=identity.contextGeneration;
            displayGeneration_=identity.compositionGeneration;
            displayOrdinal_=identity.ordinal; displayDictionary_=identity.dictionaryId;
            displayTargetKind_=identity.targetKind;
            spanApplyAckNegotiated_=identity.targetKind==QStringLiteral("span") && message.applyAck;
            displayToken_=message.token;
            insertCapability_=message.insertCapability;
            pendingNavigation_=false;
            disarmNavigationTimeout();
        }
        clearMiss();
        kind_->setText(fullTitles_[selectedIndex]); heading_->setText(message.heading);
        setTabContent(static_cast<std::size_t>(selectedIndex));
        // An already visible passive viewer only changes its contents. Showing
        // (and especially raising) on every update can make the compositor
        // reconsider focus; the first display or a re-show after close is the
        // only path that maps the window.
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        if(!wasVisible) {
            // A new display boundary is a deliberate diagnostic sample, even
            // when the same placement was last observed earlier in this
            // helper's lifetime. Subsequent unchanged geometry remains deduped.
            if(placementController_) placementController_->clearTraceSample();
            updateAdjacentPlacement();
        }
#endif
        if(!wasVisible) {
            const bool gated=firstShowShouldGate();
            if(gated) {
                const bool newBoundary=!firstShowGate_.pending();
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
                if(newBoundary) {
                    if(placementController_) placementController_->beginFirstShowBoundary();
                }
#else
                (void)newBoundary;
#endif
                firstShowGate_.begin(static_cast<std::uint64_t>(firstShowClock_.elapsed()),
                                     static_cast<std::uint64_t>(firstShowTimeoutMs_));
                refreshAndReleaseFirstShow();
                if(firstShowGate_.pending() && !firstShowTimer_->isActive()) {
                    const auto remaining=firstShowGate_.remaining(static_cast<std::uint64_t>(firstShowClock_.elapsed()));
                    firstShowTimer_->start(static_cast<int>(std::max<std::uint64_t>(1,remaining)));
                }
            } else show();
        }
        traceIdentity("display","displayable",identity.session,identity.contextGeneration,
                      identity.compositionGeneration,identity.ordinal,wasVisible?1:0,
                      (!wasVisible && isVisible())?1:0);
        if(message.applyAck && isVisible()) {
            const int current=tabs_->currentIndex();
            if(current>=0 && static_cast<std::size_t>(current)<ids_.size() &&
               static_cast<std::size_t>(current)<tabPageTokens_.size() &&
               static_cast<std::size_t>(current)<tabPageRevisions_.size()) {
                const auto index=static_cast<std::size_t>(current);
                const auto &sourceId=ids_[index];
                if(sourceId.startsWith(QStringLiteral("span-only:")) ||
                   sourceId.startsWith(QStringLiteral("electronic:")))
                    sendPageApplied(tabPageTokens_[index],tabPageRevisions_[index],sourceId,{});
            }
        }
        return true;
    }
    bool firstShowShouldGate() const {
#if defined(ATOK_DETAIL_VIEWER_TESTING) && ATOK_DETAIL_VIEWER_TESTING
        if(testPlacementApply_) return true;
#endif
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        return layerShell_ && backend_==atok::detail::LayerShellSurface::Backend::Layer && placementController_ && placementController_->started();
#else
        return false;
#endif
    }
    void cancelFirstShow() {
        firstShowGate_.cancel();
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        if(placementController_) placementController_->clearFirstShowBoundary();
#endif
        if(firstShowTimer_) firstShowTimer_->stop();
    }
    void refreshAndReleaseFirstShow() {
        if(!firstShowGate_.pending()) return;
        bool placed=false;
#if defined(ATOK_DETAIL_VIEWER_TESTING) && ATOK_DETAIL_VIEWER_TESTING
        if(testPlacementApply_) placed=testPlacementApply_();
        else
#endif
        {
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
            placed=updateAdjacentPlacement();
#endif
        }
        if(firstShowGate_.takeReady(static_cast<std::uint64_t>(firstShowClock_.elapsed()),placed)) {
            firstShowTimer_->stop();
            show();
            const auto index=tabs_->currentIndex();
            const auto appliedId=index>=0 && static_cast<std::size_t>(index)<ids_.size()
                ? ids_[static_cast<std::size_t>(index)] : QString{};
            const bool canonicalElectronic=canonicalElectronicId(appliedId);
            if(displayTargetKind_==QStringLiteral("span") && index>=0 &&
               static_cast<std::size_t>(index)<ids_.size() &&
               static_cast<std::size_t>(index)<tabPageTokens_.size() &&
               static_cast<std::size_t>(index)<tabPageRevisions_.size() &&
               tabPageTokens_[static_cast<std::size_t>(index)].startsWith(QStringLiteral("span-page-")) &&
               (appliedId.startsWith(QStringLiteral("span-only:")) || canonicalElectronic))
                sendPageApplied(tabPageTokens_[static_cast<std::size_t>(index)],
                    tabPageRevisions_[static_cast<std::size_t>(index)],
                    ids_[static_cast<std::size_t>(index)],{});
        } else if(firstShowGate_.pending() && firstShowTimer_ && !firstShowTimer_->isActive()) {
            const auto remaining=firstShowGate_.remaining(static_cast<std::uint64_t>(firstShowClock_.elapsed()));
            firstShowTimer_->start(static_cast<int>(std::max<std::uint64_t>(1,remaining)));
        }
    }
    void selectTabWithoutTraversalCancel(int index) {
        if(index<0 || index>=tabs_->count()) return;
        selectingTab_=true;
        tabs_->setCurrentIndex(index);
        selectingTab_=false;
    }
    // Resolve a producer notification to one detail tab. An unknown electronic
    // id keeps a non-homonym selection, otherwise the first dictionary wins;
    // an empty detail group is a safe no-op for the caller.
    int detailSelectIndex(int family,const QString &targetDictionaryId) const {
        const auto &ids=detailTabs_.ids;
        if(ids.empty()) return -1;
        const int first=static_cast<int>(explainTabs_.ids.size());
        auto find=[&](const QString &id) {
            const auto found=std::find(ids.begin(),ids.end(),id);
            return found==ids.end() ? -1 : first+static_cast<int>(found-ids.begin());
        };
        if(family==1) return find(QStringLiteral("homonym"));
        if(!targetDictionaryId.isEmpty()) {
            const auto found=find(targetDictionaryId);
            if(found>=0) return found;
        }
        const int current=tabs_->currentIndex();
        if(current>=first && current<first+static_cast<int>(ids.size()) &&
           ids[static_cast<std::size_t>(current-first)]!=QStringLiteral("homonym")) return current;
        for(std::size_t i=0;i<ids.size();++i)
            if(ids[i]!=QStringLiteral("homonym")) return first+static_cast<int>(i);
        return ids.empty() ? -1 : first;
    }
    void setTabContent(std::size_t index) {
        if(index>=contents_.size() || index>=images_.size()) return;
        // Any document/tab replacement invalidates the previous selection and
        // therefore the copy affordance tied to it.
        hideCopyMenu();
        auto *oldDocument=text_->document();
        auto *document=new SafeDocument(text_);
        text_->setDocument(document);
        if(oldDocument!=document) oldDocument->deleteLater();
        for(qsizetype i=0;i<images_[index].size();++i) {
            if(images_[index][i].image.isNull()) continue;
            const auto name=QStringLiteral("atok-image:%1-%2-%3-%4").arg(static_cast<qulonglong>(generation_))
                .arg(static_cast<qulonglong>(tabRevisions_[index])).arg(static_cast<qulonglong>(index))
                .arg(static_cast<qulonglong>(i+1));
            const QUrl url(name);
            document->images.insert(url,images_[index][i].image);
            document->copyRestricted.insert(url,images_[index][i].copyRestricted);
            document->addResource(QTextDocument::ImageResource,url,images_[index][i].image);
        }
        QString html=contents_[index];
        const QString prefix=QStringLiteral("atok-copy:%1-%2-%3-").arg(static_cast<qulonglong>(generation_))
            .arg(static_cast<qulonglong>(tabRevisions_[index])).arg(static_cast<qulonglong>(index));
        const auto copyHandles=QRegularExpression(
            QStringLiteral("name=\"atok-copy:(\\d+)-(\\d+)-(\\d+)-"));
        html.replace(copyHandles,QStringLiteral("name=\"atok-copy:\\1-\\2-%1-")
            .arg(static_cast<qulonglong>(index)));
        // Choose an internal sentinel prefix absent from Qt's normalized body
        // text (entities decoded and markup boundaries resolved), so user
        // content can never be mistaken for a boundary and removed.
        QTextDocument normalizedBody;
        normalizedBody.setHtml(html);
        const QString plainBody=normalizedBody.toPlainText();
        QString sentinelPrefix;
        for(quint64 nonce=0;;++nonce) {
            sentinelPrefix=QStringLiteral("X3COPYBOUNDARY_%1_%2_%3_%4_")
                .arg(static_cast<qulonglong>(generation_)).arg(static_cast<qulonglong>(tabRevisions_[index]))
                .arg(static_cast<qulonglong>(index)).arg(static_cast<qulonglong>(nonce));
            if(!plainBody.contains(sentinelPrefix)) break;
        }
        auto boundaryToken=[&](const atok::detail::CopyRegion &region,const char *edge) {
            const QString marker=QString::fromUtf8(region.marker.data(),static_cast<qsizetype>(region.marker.size()));
            const QString suffix=marker.mid(QStringLiteral("atok-copy:").size());
            return sentinelPrefix+suffix+
                QLatin1Char('_')+QLatin1String(edge)+QStringLiteral("_END");
        };
        for(const auto &region:copyRegions_[index]) {
            const QString marker=QString::fromUtf8(region.marker.data(),static_cast<qsizetype>(region.marker.size()));
            const QString markerTail=marker.startsWith(QStringLiteral("atok-copy:"))
                ? marker.mid(QStringLiteral("atok-copy:").size()) : marker;
            const QString markerId=markerTail.mid(markerTail.lastIndexOf(QLatin1Char('-'))+1);
            for(const char *edge:{"start","end"}) {
                const QString anchor=QStringLiteral("<a name=\"")+prefix+
                    markerId+QLatin1Char(':')+QLatin1String(edge)+QStringLiteral("\"></a>");
                html.replace(anchor,QStringLiteral("<span>")+boundaryToken(region,edge)+QStringLiteral("</span>"));
            }
        }
        // Cached HTML carries the tab index used when it was rendered. Scoped
        // tab removal can shift a retained linked page; retarget its opaque
        // handles when materializing the page at its new visible index.
        const auto linkHandles=QRegularExpression(
            QStringLiteral("href=\"atok-link:(\\d+)-(\\d+)-(\\d+)-(\\d+)\""));
        html.replace(linkHandles,QStringLiteral("href=\"atok-link:\\1-\\2-%1-\\4\"")
            .arg(static_cast<qulonglong>(index)));
        const auto imageHandles=QRegularExpression(
            QStringLiteral("src=\"atok-image:(\\d+)-(\\d+)-(\\d+)-(\\d+)\""));
        html.replace(imageHandles,QStringLiteral("src=\"atok-image:\\1-\\2-%1-\\4\"")
            .arg(static_cast<qulonglong>(index)));
        text_->setHtml(html);
        document->copyRegions.clear();
        const auto &regions=copyRegions_[index];
        struct Boundary { int position; int length; };
        QVector<Boundary> boundaries;
        for(const auto &region:regions) {
            int start=-1,end=-1;
            auto startCursor=document->find(boundaryToken(region,"start"));
            auto endCursor=document->find(boundaryToken(region,"end"));
            if(!startCursor.isNull()) { start=startCursor.selectionStart(); boundaries.push_back({start,static_cast<int>(startCursor.selectedText().size())}); }
            if(!endCursor.isNull()) { end=endCursor.selectionStart(); boundaries.push_back({end,static_cast<int>(endCursor.selectedText().size())}); }
            // An empty named anchor at end-of-document has no character
            // format to attach to. Its text sentinel survives HTML parsing;
            // this fallback is only for malformed/missing sentinel markup.
            if(start>=0 && end<0 && &region==&regions.back()) end=document->characterCount()-1;
            if(start>=0 && end>=start) document->copyRegions.push_back({start,end,QString::fromUtf8(region.replacement.data(),static_cast<qsizetype>(region.replacement.size()))});
        }
        std::sort(boundaries.begin(),boundaries.end(),[](const auto &a,const auto &b){return a.position>b.position;});
        for(const auto &boundary:boundaries) { QTextCursor remove(document); remove.setPosition(boundary.position); remove.setPosition(boundary.position+boundary.length,QTextCursor::KeepAnchor); remove.removeSelectedText(); }
        for(auto &region:document->copyRegions) {
            for(const auto &boundary:boundaries) {
                if(boundary.position<region.start) region.start-=boundary.length;
                if(boundary.position<region.end) region.end-=boundary.length;
            }
        }
    }
    struct AudioAssembly { double identitySession=0,identityContext=0,identityGeneration=0,identityOrdinal=0; QString identityDictionary,identityTarget,dictionary,token,requestToken; std::uint32_t key=0,format=0,total=0; std::vector<unsigned char> data; };
    bool acceptAudioChunk(const QJsonObject &o,const atok::detail::DetailMessage &message) {
        const auto &identity=message.identity;
        const double session=identity.session;
        const double context=identity.contextGeneration;
        const double generation=identity.compositionGeneration;
        const double ordinal=identity.ordinal;
        const auto &target=identity.targetKind;
        const auto &identityDictionary=identity.dictionaryId;
        const auto &dictionary=message.outerDictionaryId;
        QString token,requestToken;
        const bool hasRequestToken=o.contains("requestToken");
        if(hasRequestToken && (!boundedString(o.value("requestToken"),1024,1024,requestToken) || requestToken.isEmpty() ||
           !pendingNavigation_ || generation!=navGeneration_ || session!=navSession_ || context!=navContext_ ||
           ordinal!=navOrdinal_ || target!=displayTargetKind_ || identityDictionary!=navDictionary_ ||
           o.value("token").toString()!=navToken_ || requestToken!=navRequestToken_)) return false;
        if(session==0 || dictionary.isEmpty() || (target==QStringLiteral("candidate") && ordinal==0) ||
           (target==QStringLiteral("span") && ordinal!=0) || generation<generation_ ||
           (generation==generation_ && session==displaySession_ && context==displayContext_ &&
            ordinal==displayOrdinal_ && identityDictionary==displayDictionary_ && target==displayTargetKind_ &&
             (!hasRequestToken && o.value("token").toString()!=displayToken_)) ||
           !boundedString(o.value("token"),1024,1024,token) || token.isEmpty()) return false;
        double key=0,format=0,total=0,offset=0;
        if(!integerField(o,"key",UINT32_MAX,key)||!integerField(o,"format",UINT32_MAX,format)||(format!=16&&format!=17)||
           !integerField(o,"total",4*1024*1024,total)||total==0||!integerField(o,"offset",4*1024*1024,offset)) return false;
        std::vector<unsigned char> bytes; QString data;
        if(!boundedString(o.value("data"),87384,87384,data)||!strictBase64(data,bytes)||bytes.empty()||bytes.size()>65536||offset+bytes.size()>total) return false;
        auto it=audioChunks_.find({session,context,generation,ordinal,target,identityDictionary,dictionary,token,requestToken,static_cast<std::uint32_t>(key)});
        if(it==audioChunks_.end()) { if(offset!=0||audioReservedBytes_+total>8*1024*1024) return false; AudioAssembly a; a.identitySession=session;a.identityContext=context;a.identityGeneration=generation;a.identityOrdinal=ordinal;a.identityTarget=target;a.identityDictionary=identityDictionary;a.dictionary=dictionary;a.token=token;a.requestToken=requestToken;a.key=key;a.format=format;a.total=total;a.data.reserve(total); it=audioChunks_.emplace(AudioKey{session,context,generation,ordinal,target,identityDictionary,dictionary,token,requestToken,static_cast<std::uint32_t>(key)},std::move(a)).first; audioReservedBytes_+=total; }
        auto &a=it->second;
        if(a.dictionary!=dictionary||a.identityDictionary!=identityDictionary||a.identityTarget!=target||a.format!=format||a.total!=total||a.data.size()!=offset) {audioReservedBytes_-=a.total;audioChunks_.erase(it);return false;}
        a.data.insert(a.data.end(),bytes.begin(),bytes.end());return true;
    }
    void cancelNavigationAudio() {
        for(auto it=audioChunks_.begin();it!=audioChunks_.end();) {
            if(!it->second.requestToken.isEmpty()) { audioReservedBytes_-=it->second.total; it=audioChunks_.erase(it); }
            else ++it;
        }
    }
    void playSoundLink(const QUrl &url) {
        if(!isVisible()||tabs_->currentIndex()<0) return;
        bool ok=false; const auto value=url.toString().mid(QStringLiteral("atok-sound:").size()).toUInt(&ok);
        const auto index=static_cast<std::size_t>(tabs_->currentIndex());
        if(!ok||value==0||index>=sounds_.size()||value>sounds_[index].size()||url.toString()!=QStringLiteral("atok-sound:%1").arg(value)) return;
        audioPlayer_.play(sounds_[index][value-1]);
    }
    void openRenderedLink(const QUrl &url) {
        if (!isVisible() || url.scheme()!=QStringLiteral("atok-link")) return;
        const auto parts=url.toString().mid(QStringLiteral("atok-link:").size()).split('-');
        if (parts.size()!=4) return;
        bool ok1=false,ok2=false,ok3=false,ok4=false;
        const auto gen=parts[0].toULongLong(&ok1);
        const auto serial=parts[1].toULongLong(&ok2);
        const auto tab=parts[2].toUInt(&ok3);
        const auto index=parts[3].toUInt(&ok4);
        if (!ok1 || !ok2 || !ok3 || !ok4 || gen!=static_cast<qulonglong>(generation_) ||
            tab>=links_.size() || tab>=tabRevisions_.size() ||
            serial!=static_cast<qulonglong>(tabRevisions_[tab]) ||
            tab!=static_cast<uint>(tabs_->currentIndex()) || index==0 || index>links_[tab].size()) return;
        const QString canonical=QStringLiteral("atok-link:%1-%2-%3-%4").arg(gen).arg(serial).arg(tab).arg(index);
        if (url.toString(QUrl::FullyEncoded)!=canonical) return;
        const auto &link=links_[tab][index-1];
        if (link.kind==atok::detail::LinkKind::Dictionary) {
            // Internal A anchors (including variants inside KWIC) travel over
            // the authenticated helper channel, never through the URL opener.
            navigate(link);
            return;
        }
        if (link.kind!=atok::detail::LinkKind::External) return;
        const QUrl target(QString::fromUtf8(link.target.data(),static_cast<qsizetype>(link.target.size())),QUrl::StrictMode);
        const auto scheme=target.scheme().toLower();
        const auto encodedTarget=target.toString(QUrl::FullyEncoded);
        if (!target.isValid() || (scheme!="http" && scheme!="https") || target.host().isEmpty() ||
            !target.userInfo().isEmpty() || encodedTarget.contains('\\')) return;
        const auto decodedTarget=QUrl::fromPercentEncoding(target.toEncoded(QUrl::FullyEncoded)).toUtf8();
        for (const auto ch : decodedTarget) {
            const auto byte=static_cast<unsigned char>(ch);
            if (byte<0x20 || byte==0x7f || ch=='\\') return;
        }
        for (const auto ch : link.target) if (static_cast<unsigned char>(ch)<0x20 || static_cast<unsigned char>(ch)==0x7f || ch=='\\') return;
        externalOpener_(target);
    }
    // Emit the narrow navigate request for a user click on an internal
    // dictionary anchor. One outstanding traversal exists at a time; a newer
    // explicit click supersedes it with a fresh requestToken (the old response
    // can no longer match), and a bounded timeout clears it if the engine
    // rejects without answering. The word is sent verbatim (including a
    // trailing U+3000); it is never trimmed or normalized.
    void navigate(const atok::detail::Link &link) {
        if (!navigationHandler_) return;
        const int current=tabs_->currentIndex();
        if(current<0 || static_cast<std::size_t>(current)>=ids_.size()) return;
        const auto word=QString::fromUtf8(link.target.data(),static_cast<qsizetype>(link.target.size()));
        if (word.isEmpty() || word.size()>256) return;
        for (qsizetype index=0;index<word.size();++index) {
            const auto unit=word.at(index);
            const auto c=unit.unicode();
            if (c<0x20 || c==0x7f || c=='\\' ||
                (c==':' && !(index==2 && word.size()>3 &&
                             word.at(0).unicode()==0x5206 && word.at(1).unicode()==0x985e)) ||
                c=='/') return;
        }
        if(pendingNavigation_) { pendingNavigation_=false; disarmNavigationTimeout(); cancelNavigationAudio(); }
        const QJsonObject identity{{"session",displaySession_},{"contextGeneration",displayContext_},
            {"compositionGeneration",displayGeneration_},{"ordinal",displayOrdinal_},
            {"dictionaryId",ids_[static_cast<std::size_t>(current)]}};
        const auto requestToken=QStringLiteral("nav-%1").arg(++navigationSerial_);
        QJsonObject action{{"version",1},{"action",QStringLiteral("navigate")},{"token",displayToken_},
            {"requestToken",requestToken},{"identity",identity},{"word",word},
            };
        if(spanApplyAckNegotiated_) {
            if(current<0 || static_cast<std::size_t>(current)>=tabPageTokens_.size() ||
               static_cast<std::size_t>(current)>=tabPageRevisions_.size() ||
               tabPageTokens_[static_cast<std::size_t>(current)].isEmpty() ||
               tabPageRevisions_[static_cast<std::size_t>(current)]<=0) return;
            action.insert(QStringLiteral("pageToken"),tabPageTokens_[static_cast<std::size_t>(current)]);
            action.insert(QStringLiteral("revision"),tabPageRevisions_[static_cast<std::size_t>(current)]);
        }
        if (!navigationHandler_(action)) return;
        pendingNavigation_=true;
        navToken_=displayToken_; navRequestToken_=requestToken; navWord_=word;
        navSession_=displaySession_; navContext_=displayContext_;
        navGeneration_=displayGeneration_; navOrdinal_=displayOrdinal_;
        navDictionary_=ids_[static_cast<std::size_t>(current)];
        const QString sourcePage=static_cast<std::size_t>(current)<tabPageTokens_.size()
            ? tabPageTokens_[static_cast<std::size_t>(current)] : QString();
        const bool acknowledgedSpanPage=spanApplyAckNegotiated_ &&
            (sourcePage.startsWith(QStringLiteral("span-page-")) ||
             sourcePage.startsWith(QStringLiteral("span-result-")));
        // Pre-ack legacy span pages have no per-page token, but retain their
        // historical clicked-slot replacement behavior. Ordinary candidate
        // navigation remains provider-ID based.
        navSourceTab_=acknowledgedSpanPage ||
            (!spanApplyAckNegotiated_ && displayTargetKind_==QStringLiteral("span"))
                ? current : -1;
        // Ordinary candidate pages are keyed by the provider dictionary ID:
        // navigation updates that provider's existing tab, or appends a new
        // one. Span pages remain presentation slots replaced by the result.
        navSourceExplainCount_=static_cast<int>(explainTabs_.ids.size());
        armNavigationTimeout();
    }
    // Consume a navigation response only when it matches the outstanding
    // action exactly: version, token, requestToken, identity (source
    // dictionary), word, the unchanged sender generation and a still-visible
    // window. Anything else is a no-op that must not consume the pending action
    // (the engine can legitimately send a corrected response afterwards).
    bool navigationResult(const QJsonObject &o) {
        const auto identityValue=o.value("identity");
        if (!identityValue.isObject()) return true;
        const auto identity=identityValue.toObject();
        double session=0,context=0,generation=0,ordinal=0;
        if (!integerField(identity,"session",std::numeric_limits<std::uint32_t>::max(),session) ||
            !integerField(identity,"contextGeneration",maxJsonInteger,context) ||
            !integerField(identity,"compositionGeneration",maxJsonInteger,generation) ||
            !integerField(identity,"ordinal",std::numeric_limits<std::uint32_t>::max(),ordinal)) return true;
        QString identityDictionary,token,requestToken,word;
        if (!boundedString(identity.value("dictionaryId"),256,256,identityDictionary) ||
            !boundedString(o.value("token"),1024,1024,token) ||
            !boundedString(o.value("requestToken"),1024,1024,requestToken) ||
            !boundedString(o.value("word"),1024,1024,word)) return true;
        const auto missValue=o.value("miss");
        if (!missValue.isBool()) return true;
        const auto cancelValue=o.value("cancel");
        if(!cancelValue.isUndefined() && !cancelValue.isBool()) return true;
        const bool cancelled=cancelValue.isBool() && cancelValue.toBool();
        QString pageToken;
        double pageRevision=0;
        const bool requiresApplyAck=spanApplyAckNegotiated_;
        if(requiresApplyAck && !cancelled && !missValue.toBool() &&
           (!boundedString(o.value("pageToken"),1024,1024,pageToken) || pageToken.isEmpty() ||
            !integerField(o,"revision",maxJsonInteger,pageRevision) || !pageRevision ||
            !o.value("applyAck").isBool() || !o.value("applyAck").toBool())) return true;
        if (!pendingNavigation_ || !isVisible() || generation_!=navGeneration_ ||
            session!=navSession_ || context!=navContext_ || generation!=navGeneration_ || ordinal!=navOrdinal_ ||
            identityDictionary!=navDictionary_ || token!=navToken_ ||
            requestToken!=navRequestToken_ || word!=navWord_) return true;
        const auto consumeNavigation=[this] {
            disarmNavigationTimeout();
            pendingNavigation_=false;
        };
        // An engine-side cancellation (worker error or rejected traversal) is
        // deliberately not a miss: clear only the pending action and keep the
        // previously shown body/title untouched.
        if (cancelled) { consumeNavigation(); cancelNavigationAudio(); return true; }
        if (missValue.toBool()) { consumeNavigation(); cancelNavigationAudio(); showMiss(); return true; }
        const auto dictionaryValue=o.value("dictionary");
        if (!dictionaryValue.isObject()) { consumeNavigation(); cancelNavigationAudio(); return true; }
        const auto dictionary=dictionaryValue.toObject();
        QString id,name,body,format;
        if (!boundedString(dictionary.value("id"),256,256,id) || id.isEmpty() ||
            !boundedString(dictionary.value("name"),1024,256,name) || name.isEmpty() ||
            !boundedString(dictionary.value("body"),262144,262144,body) ||
            !boundedString(dictionary.value("format"),32,32,format) || format!=QStringLiteral("atok")) {
            consumeNavigation(); cancelNavigationAudio(); return true;
        }
        // A navigation entry belongs to detail, never to an explanation-owned
        // tab. Reject this response before consuming the pending request or
        // touching either scope, so a later valid result can still complete it.
        if(std::find(explainTabs_.ids.begin(),explainTabs_.ids.end(),id)!=explainTabs_.ids.end())
            return true;
        consumeNavigation();
        // Explanation tabs are composed ahead of detail. Preserve the
        // clicked source slot across explanation insertion/removal without
        // resolving by ID (which may be duplicated across detail slots).
        const int sourceSlot=navSourceTab_>=0
            ? navSourceTab_+static_cast<int>(explainTabs_.ids.size())-navSourceExplainCount_
            : -1;
        int sourceGroupIndex=-1;
        int index=-1;
        if(sourceSlot>=0) {
            if(static_cast<std::size_t>(sourceSlot)>=ids_.size() ||
               ids_[static_cast<std::size_t>(sourceSlot)]!=navDictionary_) {
                navSourceTab_=-1;
                cancelNavigationAudio();
                return true;
            }
            if(spanApplyAckNegotiated_) {
                if(detailTabs_.ids.empty()) {
                    navSourceTab_=-1;
                    cancelNavigationAudio();
                    return true;
                }
                sourceGroupIndex=detailGroupIndexForViewerSlot(sourceSlot,ids_,detailTabs_.ids);
                if(sourceGroupIndex<0) {
                    navSourceTab_=-1;
                    cancelNavigationAudio();
                    return true;
                }
            } else if(!detailTabs_.ids.empty()) {
                sourceGroupIndex=detailGroupIndexForViewerSlot(sourceSlot,ids_,detailTabs_.ids);
                if(sourceGroupIndex<0) {
                    navSourceTab_=-1;
                    cancelNavigationAudio();
                    return true;
                }
            }
            // A q26 span tab is a presentation slot, not a dictionary
            // identity. Replace the clicked slot with q27's resolved entry;
            // appending it would leave a duplicate-looking source tab behind.
            index=sourceSlot;
        } else {
            for (std::size_t i=0;i<ids_.size();++i)
                if (ids_[i]==id) { index=static_cast<int>(i); break; }
        }
        navSourceTab_=-1;
        const bool append=index<0;
        if (append && ids_.size()>=11) { cancelNavigationAudio(); return true; }
        if(append) index=detailTabs_.ids.empty()
            ? static_cast<int>(ids_.size())
            : static_cast<int>(explainTabs_.ids.size()+detailTabs_.ids.size());
        RenderedEntry rendered;
        QVector<DecodedImage> decodedImages;
        std::uint64_t revision=0;
        try {
            std::vector<atok::detail::MarkupResource> resources;
            if(!parseResources(dictionary.value("resources"),resources)) { cancelNavigationAudio(); return true; }
            bool navigationAudioValid=true;
            bool hadNavigationAudio=false;
            for(auto it=audioChunks_.begin();it!=audioChunks_.end();) {
                auto &assembly=it->second;
                const bool forThisRequest=!assembly.requestToken.isEmpty() &&
                    assembly.identitySession==navSession_ && assembly.identityContext==navContext_ &&
                    assembly.identityGeneration==navGeneration_ && assembly.identityOrdinal==navOrdinal_ &&
                    assembly.identityTarget==displayTargetKind_ && assembly.identityDictionary==navDictionary_ &&
                    assembly.token==navToken_ && assembly.requestToken==navRequestToken_;
                if(!forThisRequest) { ++it; continue; }
                hadNavigationAudio=true;
                bool attached=false;
                if(assembly.dictionary==id && assembly.data.size()==assembly.total) {
                    for(auto &resource:resources) {
                        if(resource.type==3 && resource.key==assembly.key && resource.format==assembly.format && resource.data.empty()) {
                            resource.data=std::move(assembly.data); attached=true; break;
                        }
                    }
                }
                if(!attached) navigationAudioValid=false;
                audioReservedBytes_-=assembly.total;
                it=audioChunks_.erase(it);
            }
            if(hadNavigationAudio && !navigationAudioValid) {
                audioPlayer_.stop();
                if(index>=0 && static_cast<std::size_t>(index)<sounds_.size())
                    sounds_[static_cast<std::size_t>(index)].clear();
                return true;
            }
            revision=++renderSerial_;
            rendered=renderAtokEntry(body,resources,static_cast<std::uint64_t>(generation_),
                revision,static_cast<std::size_t>(index));
            decodedImages=decodeImages(rendered.images);
            replaceBrokenImageTags(rendered.html,decodedImages,static_cast<std::uint64_t>(generation_),
                revision,static_cast<std::size_t>(index));
        } catch (...) { cancelNavigationAudio(); return true; }
        {
            QScopedValueRollback<bool> suppressTabReceipts(applyingDisplay_,true);
            if (append) {
                auto idsPosition=ids_.begin()+index;
                ids_.insert(idsPosition,id);
                fullTitles_.insert(index,name);
                contents_.emplace(contents_.begin()+index);
                links_.emplace(links_.begin()+index);
                images_.emplace(images_.begin()+index);
                copyRegions_.emplace(copyRegions_.begin()+index);
                sounds_.emplace(sounds_.begin()+index);
                tabRevisions_.insert(tabRevisions_.begin()+index,revision);
                const int tab=tabs_->insertTab(index,name);
                tabs_->setTabToolTip(tab,name);
                tabPageTokens_.emplace(tabPageTokens_.begin()+index);
                tabPageRevisions_.insert(tabPageRevisions_.begin()+index,0);
            } else {
                tabRevisions_[static_cast<std::size_t>(index)]=revision;
            }
            audioPlayer_.stop();
            contents_[static_cast<std::size_t>(index)]=rendered.html;
            links_[static_cast<std::size_t>(index)]=std::move(rendered.links);
            images_[static_cast<std::size_t>(index)]=std::move(decodedImages);
            copyRegions_[static_cast<std::size_t>(index)]=std::move(rendered.copyRegions);
            sounds_[static_cast<std::size_t>(index)]=std::move(rendered.sounds);
            fullTitles_[static_cast<std::size_t>(index)]=name;
            ids_[static_cast<std::size_t>(index)]=id;
            tabs_->setTabText(index,name);
            tabs_->setTabToolTip(index,name);
            static_cast<CompactTabBar *>(tabs_)->setFullTitles(fullTitles_);
            tabs_->setVisible(fullTitles_.size()>1);
            tabs_->setCurrentIndex(index);
        }
        // Only the resolved dictionary identity changes; the candidate
        // heading, homonym sections and window geometry stay untouched.
        displayDictionary_=id;
        kind_->setText(name);
        setTabContent(static_cast<std::size_t>(index));
        setWindowTitle(name);
        clearMiss();
        if(static_cast<std::size_t>(index)>=tabPageTokens_.size()) {
            tabPageTokens_.resize(static_cast<std::size_t>(index)+1);
            tabPageRevisions_.resize(static_cast<std::size_t>(index)+1);
        }
        if(requiresApplyAck && isVisible()) {
            tabPageTokens_[static_cast<std::size_t>(index)]=pageToken;
            tabPageRevisions_[static_cast<std::size_t>(index)]=pageRevision;
            sendPageApplied(pageToken,pageRevision,id,word);
        } else { tabPageTokens_[static_cast<std::size_t>(index)].clear();
                 tabPageRevisions_[static_cast<std::size_t>(index)]=0; }
        // Navigation results are part of the detail producer's owned group.
        // Keep every parallel ScopedTabs vector aligned, not only its id list:
        // scoped hide/replace rebuilds the shared tab bar from this snapshot.
        if(!detailTabs_.ids.empty()) {
            const auto groupIt=std::find(detailTabs_.ids.begin(),detailTabs_.ids.end(),id);
            std::size_t groupIndex;
            if(sourceSlot>=0 && spanApplyAckNegotiated_) {
                groupIndex=static_cast<std::size_t>(sourceGroupIndex);
                detailTabs_.ids[groupIndex]=id;
            } else if(sourceSlot>=0) {
                groupIndex=static_cast<std::size_t>(sourceGroupIndex);
                if(groupIndex>=detailTabs_.ids.size()) return true;
                detailTabs_.ids[groupIndex]=id;
            } else if(groupIt==detailTabs_.ids.end()) {
                groupIndex=detailTabs_.ids.size();
                detailTabs_.ids.push_back(id);
                detailTabs_.titles.push_back(name);
                detailTabs_.contents.emplace_back();
                detailTabs_.links.emplace_back();
                detailTabs_.images.emplace_back();
                detailTabs_.copyRegions.emplace_back();
                detailTabs_.sounds.emplace_back();
                detailTabs_.revisions.push_back(0);
                detailTabs_.pageTokens.emplace_back();
                detailTabs_.pageRevisions.push_back(0);
            } else groupIndex=static_cast<std::size_t>(groupIt-detailTabs_.ids.begin());
            const auto i=static_cast<std::size_t>(index);
            detailTabs_.titles[groupIndex]=fullTitles_[index];
            detailTabs_.contents[groupIndex]=contents_[i];
            detailTabs_.links[groupIndex]=links_[i];
            detailTabs_.images[groupIndex]=images_[i];
            detailTabs_.copyRegions[groupIndex]=copyRegions_[i];
            detailTabs_.sounds[groupIndex]=sounds_[i];
            detailTabs_.revisions[groupIndex]=tabRevisions_[i];
            detailTabs_.pageTokens[groupIndex]=tabPageTokens_[i];
            detailTabs_.pageRevisions[groupIndex]=tabPageRevisions_[i];
        }
        return true;
    }
    void sendPageApplied(const QString &pageToken,double revision,const QString &dictionaryId,
                         const QString &word) {
        if(!navigationHandler_ || !isVisible() || pageToken.isEmpty() || revision<=0) return;
        const QJsonObject identity{{"session",displaySession_},{"contextGeneration",displayContext_},
            {"compositionGeneration",displayGeneration_},{"ordinal",displayOrdinal_},
            {"dictionaryId",dictionaryId}};
        const QJsonObject applied{{"version",1},{"action",QStringLiteral("navigation-applied")},
            {"token",displayToken_},{"requestToken",word.isEmpty()
                ? QStringLiteral("root") : navRequestToken_},
            {"pageToken",pageToken},{"revision",revision},{"identity",identity},{"word",word}};
        navigationHandler_(applied);
    }
    static QString sourcePageToken(const QString &base,const QString &dictionaryId) {
        if(base.isEmpty() || dictionaryId.isEmpty()) return {};
        return base+QStringLiteral(":")+dictionaryId;
    }
    // A bounded timeout keeps one unanswered traversal from permanently
    // disabling the navigation feature. The viewer never retries by itself.
    void armNavigationTimeout() {
        if (!navigationTimer_) {
            navigationTimer_=new QTimer(this);
            navigationTimer_->setSingleShot(true);
            navigationTimer_->setInterval(4000);
            connect(navigationTimer_,&QTimer::timeout,this,[this]{ pendingNavigation_=false; cancelNavigationAudio(); });
        }
        navigationTimer_->start();
    }
    void disarmNavigationTimeout() { if (navigationTimer_) navigationTimer_->stop(); }
    // A miss is explicitly non-modal: no new tab, browser, title change or
    // substitution of the previously shown body. The status label is created
    // lazily so ordinary displays keep the original label set and geometry.
    void showMiss() {
        if (!miss_) {
            if (auto *layout=static_cast<QVBoxLayout *>(this->layout())) {
                miss_=new QLabel(this);
                miss_->setTextFormat(Qt::PlainText);
                miss_->setFocusPolicy(Qt::NoFocus);
                miss_->setWordWrap(true);
                miss_->setMinimumWidth(0);
                layout->addWidget(miss_);
            }
        }
        if (miss_) {
            miss_->setText(QStringLiteral("該当する項目がありません"));
            miss_->setVisible(isVisible());
        }
        if (text_) text_->setToolTip(QStringLiteral("該当する項目がありません"));
    }
    void clearMiss() {
        if (text_) text_->setToolTip(QString());
        if (miss_) miss_->hide();
    }
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
    void startPlacementReceiver() {
        placementController_=std::make_unique<atok::detail::KWinPlacementController>(placementPane_,this);
        placementController_->setTraceContext(traceEnabled_,backendName());
        placementController_->setChangedHandler([this]{ updateAdjacentPlacement(); });
        placementController_->setAcceptedHandler([this]{ refreshAndReleaseFirstShow(); });
        QString error;
        if (!placementController_->start(&error, !testNoPlacementScript_)) {
            placementController_->traceBusUnavailable(QSizeF(width(),height()));
            return;
        }
    }
    // Apply the current decision and report whether that same decision left the
    // surface ready. Do not derive readiness from applyPlacement()'s changed
    // return: an unchanged, already-ready placement is still ready.
    bool updateAdjacentPlacement() {
        if (!layerShell_ || backend_!=atok::detail::LayerShellSurface::Backend::Layer || placementUpdating_) return false;
        QScopedValueRollback<bool> guard(placementUpdating_, true);
        auto *handle=windowHandle(); if(!handle) return false;
#if defined(ATOK_DETAIL_VIEWER_TESTING) && ATOK_DETAIL_VIEWER_TESTING
        const auto result=testPlacementDecision_ ? testPlacementDecision_() :
            (placementController_ ? placementController_->decision(QSizeF(width(),height())) : atok::detail::PlacementDecision{});
#else
        const auto result=placementController_ ? placementController_->decision(QSizeF(width(),height())) : atok::detail::PlacementDecision{};
#endif
        // Fallback is a pre-show placement, not a correction for a transient
        // lease loss. Moving an already placed, visible window to the fixed
        // corner makes one ambiguous KWin heartbeat visible as a flash. Keep
        // the last authenticated adjacent position until a new lease or a real
        // display boundary; the stale candidate rectangle is never reused.
        if (!result.placed && isVisible() && surface_.adjacentApplied()) return false;
        surface_.applyPlacement(handle,result.placed,result.local);
        return result.placed && surface_.adjacentApplied();
    }
#endif
protected:
    bool event(QEvent *event) override {
        // Only activation/focus metadata is recorded, and only when the detail
        // trace is enabled. Mouse move, wheel and other high-rate Qt events are
        // deliberately not traced.
        if (traceEnabled_) {
            switch (event->type()) {
            case QEvent::Show: traceWindow("show"); break;
            case QEvent::Hide: traceWindow("hidden"); break;
            case QEvent::WindowActivate: traceWindow("WindowActivate"); break;
            case QEvent::WindowDeactivate: traceWindow("WindowDeactivate"); break;
            case QEvent::FocusIn: traceWindow("FocusIn"); break;
            case QEvent::FocusOut: traceWindow("FocusOut"); break;
            case QEvent::ActivationChange: {
                const bool active=QApplication::activeWindow()!=nullptr;
                const bool self=QApplication::activeWindow()==this;
                std::fprintf(stderr,"ATOK detail component=viewer event=activeChanged active=%d self=%d backend=%s\n",
                    active?1:0,self?1:0,backendName());
                std::fflush(stderr);
                break;
            }
            default: break;
            }
        }
        return QWidget::event(event);
    }
    // A size change changes which side fits; recompute from the current lease
    // without mapping, raising or activating the surface. The update has its
    // own reentrancy guard.
    void resizeEvent(QResizeEvent *event) override {
        hideCopyMenu();
        QWidget::resizeEvent(event);
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        updateAdjacentPlacement();
#endif
    }
    // The helper is driven by stdin and must survive a user closing the window
    // (for example with the window manager's close button). Keep the process
    // alive so the next valid display can reveal the same window again.
    void closeEvent(QCloseEvent *event) override {
        cancelFirstShow();
        event->accept();
        detailTombstone_=std::max(detailTombstone_,detailGeneration_);
        explainTombstone_=std::max(explainTombstone_,explainGeneration_);
        audioPlayer_.stop();
        pendingNavigation_=false;
        cancelNavigationAudio();
        hide();
    }
private:
    struct ScopedTabs {
        std::vector<QString> ids,contents;
        std::vector<QString> pageTokens;
        QStringList titles;
        std::vector<std::vector<atok::detail::Link>> links;
        std::vector<QVector<DecodedImage>> images;
        std::vector<std::vector<atok::detail::CopyRegion>> copyRegions;
        std::vector<std::vector<atok::detail::Sound>> sounds;
        std::vector<std::uint64_t> revisions;
        std::vector<double> pageRevisions;
        QString heading,kind;
    };
    void clearScopedTab(const QString &id) {
        auto found=std::find(ids_.begin(),ids_.end(),id);
        if(found==ids_.end()) return;
        const auto i=static_cast<std::size_t>(found-ids_.begin());
        ids_.erase(found); contents_.erase(contents_.begin()+static_cast<std::ptrdiff_t>(i));
        fullTitles_.removeAt(static_cast<qsizetype>(i)); tabRevisions_.erase(tabRevisions_.begin()+static_cast<std::ptrdiff_t>(i));
        if(i<tabPageTokens_.size()) tabPageTokens_.erase(tabPageTokens_.begin()+static_cast<std::ptrdiff_t>(i));
        if(i<tabPageRevisions_.size()) tabPageRevisions_.erase(tabPageRevisions_.begin()+static_cast<std::ptrdiff_t>(i));
        sounds_.erase(sounds_.begin()+static_cast<std::ptrdiff_t>(i)); links_.erase(links_.begin()+static_cast<std::ptrdiff_t>(i));
        images_.erase(images_.begin()+static_cast<std::ptrdiff_t>(i)); copyRegions_.erase(copyRegions_.begin()+static_cast<std::ptrdiff_t>(i));
        tabs_->removeTab(static_cast<int>(i)); tabs_->setVisible(ids_.size()>1);
        if(ids_.empty()) { hide(); return; }
        const int selected=std::clamp(tabs_->currentIndex(),0,tabs_->count()-1);
        kind_->setText(fullTitles_[selected]); setWindowTitle(fullTitles_[selected]); setTabContent(static_cast<std::size_t>(selected));
    }
    void clearContentForContext() {
        detailTabs_={}; explainTabs_={};
        ids_.clear(); contents_.clear(); fullTitles_.clear(); tabRevisions_.clear(); sounds_.clear(); links_.clear(); images_.clear(); copyRegions_.clear();
        tabPageTokens_.clear(); tabPageRevisions_.clear(); spanApplyAckNegotiated_=false;
        while(tabs_->count()) tabs_->removeTab(tabs_->count()-1);
        tabs_->hide(); hide();
    }
    const char *backendName() const {
        switch (backend_) {
        case atok::detail::LayerShellSurface::Backend::Offscreen: return "offscreen";
        case atok::detail::LayerShellSurface::Backend::Xcb: return "xcb";
        case atok::detail::LayerShellSurface::Backend::Layer: return "layer";
        case atok::detail::LayerShellSurface::Backend::LayerUnavailable: return "layer-unavailable";
        case atok::detail::LayerShellSurface::Backend::QtToplevel: break;
        }
        return "qt-toplevel";
    }
    void configureBackend() {
        const auto configured=atok::detail::LayerShellSurface::configureBackend(
            [this]() -> QWindow * {
                if (!windowHandle()) (void)winId();
                return windowHandle();
            },QGuiApplication::platformName());
        backend_=configured.backend;
        layerProtocol_=configured.protocolAdvertised;
        layerShell_=configured.layerShellConfigured;
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        // Only the native-Wayland layer backend has a geometry receiver. X11,
        // offscreen and ordinary Qt toplevels keep their fixed placement.
        if (backend_==atok::detail::LayerShellSurface::Backend::Layer) startPlacementReceiver();
#endif
        traceStartup();
    }
    void traceStartup() const {
        if (!traceEnabled_) return;
        std::fprintf(stderr,
            "ATOK detail component=viewer event=startup backend=%s layer_protocol=%d layer_shell=%d\n",
            backendName(),layerProtocol_?1:0,layerShell_?1:0);
        std::fflush(stderr);
    }
    void traceWindow(const char *event) const {
        std::fprintf(stderr,"ATOK detail component=viewer event=%s backend=%s visible=%d active=%d\n",
            event,backendName(),isVisible()?1:0,isActiveWindow()?1:0);
        std::fflush(stderr);
    }
    void traceIdentity(const char *event,const char *reason,double session,double context,
                       double generation,double ordinal,int visible,int shown) const {
        if (!traceEnabled_) return;
        std::fprintf(stderr,
            "ATOK detail component=viewer event=%s reason=%s backend=%s session=%.0f context=%.0f "
            "generation=%.0f ordinal=%.0f visible=%d shown=%d\n",
            event,reason,backendName(),session,context,generation,ordinal,visible,shown);
        std::fflush(stderr);
    }
    QLabel *heading_=nullptr,*kind_=nullptr;
    QTabBar *tabs_=nullptr;
    QTextBrowser *text_=nullptr;
    ViewerCopyMenu *copyMenu_=nullptr;
    bool copyMenuPressPending_=false;
    std::vector<QString> contents_;
    std::vector<std::vector<atok::detail::Link>> links_;
    std::vector<QVector<DecodedImage>> images_;
    std::vector<std::vector<atok::detail::CopyRegion>> copyRegions_;
    std::vector<std::vector<atok::detail::Sound>> sounds_;
    atok::detail::AudioPlayer audioPlayer_;
    struct AudioKey { double s,c,g,o; QString target,identityDictionary,d,t,r; std::uint32_t k; bool operator<(const AudioKey &x) const {return std::tie(s,c,g,o,target,identityDictionary,d,t,r,k)<std::tie(x.s,x.c,x.g,x.o,x.target,x.identityDictionary,x.d,x.t,x.r,x.k);} };
    std::map<AudioKey,AudioAssembly> audioChunks_;
    std::size_t audioReservedBytes_=0;
    std::function<bool(const QUrl &)> externalOpener_;
    NavigationHandler navigationHandler_;
    InsertHandler insertHandler_;
    bool insertCapability_=false;
    std::uint64_t insertSerial_=0;
    QStringList fullTitles_;
    std::vector<QString> ids_;
    // Viewer-local monotonic render revision counter. Each tab stores the
    // revision of its currently rendered contents, so a navigation update
    // invalidates only that tab's older handles while untouched tabs stay
    // clickable even though the sender generation is unchanged.
    std::uint64_t renderSerial_=0;
    std::vector<std::uint64_t> tabRevisions_;
    std::uint64_t navigationSerial_=0;
    bool pendingNavigation_=false;
    bool spanApplyAckNegotiated_=false;
    int navSourceTab_=-1;
    int navSourceExplainCount_=0;
    bool applyingDisplay_=false;
    // Set while a notification-driven tab select is applied, so the
    // currentChanged handler does not treat it as a user navigation boundary.
    bool selectingTab_=false;
    QString displayToken_,navToken_,navRequestToken_,navWord_,navDictionary_;
    std::vector<QString> tabPageTokens_;
    std::vector<double> tabPageRevisions_;
    double navSession_=0,navContext_=0,navGeneration_=0,navOrdinal_=0;
    QLabel *miss_=nullptr;
    QTimer *navigationTimer_=nullptr;
    QTimer *firstShowTimer_=nullptr;
    QElapsedTimer firstShowClock_;
    atok::detail::FirstShowGate firstShowGate_;
    int firstShowTimeoutMs_=1000;
#if defined(ATOK_DETAIL_VIEWER_TESTING) && ATOK_DETAIL_VIEWER_TESTING
    std::function<bool()> testPlacementApply_;
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
    std::function<atok::detail::PlacementDecision()> testPlacementDecision_;
#endif
#endif
    double generation_=0;
    double contextGeneration_=-1, contextSession_=0;
    double detailGeneration_=0, explainGeneration_=0, detailTombstone_=0, explainTombstone_=0;
    ScopedTabs detailTabs_,explainTabs_;
    double displaySession_=0,displayContext_=0,displayGeneration_=0,displayOrdinal_=0;
    QString displayDictionary_;
    QString displayTargetKind_;
    bool traceEnabled_=false;
    bool layerProtocol_=false;
    bool layerShell_=false;
    QString placementPane_;
    bool testNoPlacementScript_=false;
    atok::detail::LayerShellSurface surface_;
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
    std::unique_ptr<atok::detail::KWinPlacementController> placementController_;
    bool placementUpdating_=false;
#endif
    atok::detail::LayerShellSurface::Backend backend_=atok::detail::LayerShellSurface::Backend::QtToplevel;
};

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    // Closing the detail window only hides it; stdin EOF remains the single
    // normal shutdown path for the helper.
    app.setQuitOnLastWindowClosed(false);
    QString pane;
    for(int i=1;i+1<argc;++i) if(std::string(argv[i])=="--pane") pane=QString::fromLocal8Bit(argv[i+1]);
    if(!pane.isEmpty() && pane!=QStringLiteral("explain")) return 2;
    Viewer viewer({}, {}, QStringLiteral("/usr/bin/ffplay"), pane);
    if(pane==QStringLiteral("explain")) viewer.setWindowTitle(QStringLiteral("ATOK 校正解説"));
    // The helper shares one duplex socket with the engine (dup2 onto stdin).
    // Navigation requests travel back on that same fd; the process stdout is
    // left to the caller. On a plain pipe/regular stdin the write fails and the
    // navigation feature degrades to disabled without affecting input.
    ReverseWriter reverseWriter(STDIN_FILENO);
    viewer.setNavigationHandler([&reverseWriter](const QJsonObject &action){ return reverseWriter.send(action); });
    // The viewer can only expose/emit this action when a future engine
    // explicitly negotiates insertCapability in a display frame. Current
    // production FE frames never set that capability.
    viewer.setInsertHandler([&reverseWriter](const QJsonObject &action){ return reverseWriter.send(action); });
    const int flags=::fcntl(STDIN_FILENO,F_GETFL,0);
    if (flags<0 || ::fcntl(STDIN_FILENO,F_SETFL,flags|O_NONBLOCK)<0) return 2;
    FrameReader reader([&viewer](const QJsonObject &message){return viewer.message(message);});
    QSocketNotifier notifier(STDIN_FILENO,QSocketNotifier::Read);
    QObject::connect(&notifier,&QSocketNotifier::activated,&viewer,[&]{
        char buffer[4096];
        // Limit work per event-loop turn; a hot sender cannot starve Qt events.
        for (int nread=0;nread<16;++nread) {
            const auto n=::read(STDIN_FILENO,buffer,sizeof(buffer));
            if (n>0) { if (!reader.feed(QByteArray(buffer,static_cast<qsizetype>(n)))) { viewer.stopAudio(); viewer.hide(); notifier.setEnabled(false); app.exit(2); return; } continue; }
            if (n==0) { reader.finish(); viewer.stopAudio(); viewer.hide(); notifier.setEnabled(false); app.exit(reader.failed()?2:0); return; }
            if (errno==EINTR) { --nread; continue; }
            if (errno==EAGAIN || errno==EWOULDBLOCK) return;
            viewer.stopAudio(); viewer.hide(); notifier.setEnabled(false); app.exit(2); return;
        }
    });
    return app.exec();
}
