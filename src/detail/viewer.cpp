#include "detail_model.h"
#include "../ipc/detail_limits.h"
#include "audio_player.h"
#include "first_show_gate.h"
#include "../fcitx5/trace_flags.h"

#include <QApplication>
#include <QBuffer>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QFontMetrics>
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
#include <string>
#include <stdexcept>
#include <tuple>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
#include <LayerShellQt/Window>
#include <qguiapplication_platform.h>
#include <cstring>
#include <wayland-client.h>
#endif

#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
#include "placement_bus.h"
#include "placement_script.h"
#include <memory>
#endif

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
    explicit SafeBrowser(QWidget *parent=nullptr):QTextBrowser(parent) { setDocument(new SafeDocument(this)); }
    SafeDocument *safeDocument() const { return static_cast<SafeDocument *>(document()); }
    QVariant loadResource(int type,const QUrl &url) override { return safeDocument()->lookup(type,url); }
protected:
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
constexpr double maxJsonInteger=9007199254740991.0; // 2^53-1: exact IEEE-754 JSON integer range.
bool integerField(const QJsonObject &object,const char *name,double maximum,double &out) {
    const auto value=object.value(QLatin1String(name));
    if (!value.isDouble()) return false;
    out=value.toDouble();
    return std::isfinite(out) && out>=0 && out<=maximum && std::floor(out)==out;
}
bool boundedString(const QJsonValue &v,std::size_t maxBytes,std::size_t maxUnits,QString &out);
bool strictBase64(const QString &input,std::vector<unsigned char> &out) {
    const auto bytes=input.toLatin1();
    if(bytes.size()%4 || bytes.size()>262144) return false;
    auto value=[](char c)->int {
        if(c>='A'&&c<='Z') return c-'A';
        if(c>='a'&&c<='z') return c-'a'+26;
        if(c>='0'&&c<='9') return c-'0'+52;
        if(c=='+') return 62;
        if(c=='/') return 63;
        return -1;
    };
    out.clear(); out.reserve(static_cast<std::size_t>(bytes.size()/4)*3);
    for(qsizetype i=0;i<bytes.size();i+=4) {
        const bool last=i+4==bytes.size();
        int a=value(bytes[i]),b=value(bytes[i+1]);
        int c=bytes[i+2]=='='?-2:value(bytes[i+2]);
        int d=bytes[i+3]=='='?-2:value(bytes[i+3]);
        if(a<0||b<0||c==-1||d==-1||(!last&&(c==-2||d==-2))||(c==-2&&d!=-2)) return false;
        if(c==-2 && (b&15)) return false;
        if(d==-2 && c>=0 && (c&3)) return false;
        out.push_back(static_cast<unsigned char>((a<<2)|(b>>4)));
        if(c>=0) out.push_back(static_cast<unsigned char>((b<<4)|(c>>2)));
        if(d>=0) out.push_back(static_cast<unsigned char>((c<<6)|d));
    }
    return true;
}
bool parseResources(const QJsonValue &value,std::vector<atok::detail::MarkupResource> &out) {
    if(value.isUndefined()) { out.clear(); return true; }
    if(!value.isArray()) return false;
    const auto array=value.toArray();
    if(array.size()>65536) return false;
    out.clear(); out.reserve(static_cast<std::size_t>(array.size()));
    std::size_t aggregate=0;
    for(const auto &v:array) {
        if(!v.isObject()) return false;
        const auto o=v.toObject(); double type=0,key=0,format=0;
        if(!integerField(o,"type",std::numeric_limits<std::uint32_t>::max(),type)||
           !integerField(o,"key",std::numeric_limits<std::uint32_t>::max(),key)||
           !integerField(o,"format",std::numeric_limits<std::uint32_t>::max(),format)) return false;
        QString text,data;
        if(!boundedString(o.value("text"),4096,4096,text)||!boundedString(o.value("data"),262144,262144,data)) return false;
        atok::detail::MarkupResource r{static_cast<std::uint32_t>(type),static_cast<std::uint32_t>(key),
            static_cast<std::uint32_t>(format),text.toUtf8().toStdString(),{}};
        if(r.type==1 && (r.key>255 || r.format!=0 || !data.isEmpty())) return false;
        if(r.type==2 && (r.key<1 || r.key>3 || r.format!=0 || !data.isEmpty())) return false;
        if(r.type==4 && (r.key!=0 || r.format!=0 || !data.isEmpty())) return false;
        if(r.type==3) {
            if(!text.isEmpty()) return false;
            if(r.format==0) { if(!data.isEmpty()) return false; }
            else if(!strictBase64(data,r.data)) return false;
        } else if(r.type!=1 && r.type!=2 && r.type!=4) {
            if(!strictBase64(data,r.data)) return false;
        }
        aggregate+=r.data.size();
        if(aggregate>262144) return false;
        out.push_back(std::move(r));
    }
    return true;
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
bool boundedString(const QJsonValue &v,std::size_t maxBytes,std::size_t maxUnits,QString &out) {
    if (!v.isString()) return false;
    out=v.toString();
    return static_cast<std::size_t>(out.toUtf8().size())<=maxBytes && static_cast<std::size_t>(out.size())<=maxUnits;
}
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

#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
// Experimental native-Wayland policy. KeyboardInteractivityNone makes the
// compositor treat this surface as non-focusable; activateOnShow=false keeps
// the layer surface from requesting activation even on compositors that would
// otherwise activate a newly mapped surface. LayerTop and no exclusive zone
// keep the window above normal content without reserving desktop space.
// Anchors/margins are only a first placement (top-right, 12 px from each
// anchored edge); they are not tied to the candidate window's geometry.
void applyDetailLayerShellSettings(LayerShellQt::Window *window)
{
    window->setLayer(LayerShellQt::Window::LayerTop);
    window->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    window->setActivateOnShow(false);
    window->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorRight);
    window->setMargins(QMargins(0,12,12,0));
    window->setExclusiveZone(0);
    window->setScope(QStringLiteral("atok-detail-viewer"));
}

#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
// Change only the anchored edge and margins. Layer, keyboard interactivity and
// focus policy stay untouched so a placement update cannot remap or activate
// an existing layer surface.
void applyDetailLayerPlacementSettings(LayerShellQt::Window *window,bool placed,const QPointF &local)
{
    if (!window) return;
    if (!placed) {
        window->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
            | LayerShellQt::Window::AnchorRight);
        window->setMargins(QMargins(0,12,12,0));
        return;
    }
    window->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)
        | LayerShellQt::Window::AnchorLeft);
    window->setMargins(QMargins(static_cast<int>(std::lround(local.x())),
                                static_cast<int>(std::lround(local.y())),0,0));
}

// Convert a logical desktop position into margins for a top/left anchored
// layer surface on the same output. DPR is deliberately not involved.
std::optional<QPointF> detailLocalPlacement(const QRectF &candidate,const QRectF &bounds,
                                            const QSizeF &viewerSize,const QPointF &screenOrigin)
{
    const auto desktop=atok::detail::adjacentPlacement(candidate,bounds,viewerSize);
    if (!desktop) return std::nullopt;
    return QPointF(desktop->x()-screenOrigin.x(),desktop->y()-screenOrigin.y());
}
#endif

struct LayerShellGlobalProbe {
    bool layerShell=false;
};

void registryGlobal(void *data,wl_registry *,std::uint32_t,const char *interface,std::uint32_t)
{
    if (std::strcmp(interface,"zwlr_layer_shell_v1")==0)
        static_cast<LayerShellGlobalProbe *>(data)->layerShell=true;
}

const wl_registry_listener registryListener={registryGlobal,nullptr};

// Check the compositor's advertised globals through Qt's public native
// interface. The probe uses a separate registry on Qt's existing connection and
// does not use private Qt headers. If the global is absent we do not create a
// normal xdg-toplevel as a silent fallback (that could take keyboard focus in
// exactly the case this experimental path is meant to avoid).
bool layerShellProtocolAdvertised()
{
    auto *application=qApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!application || !application->display()) return false;
    auto *display=application->display();
    auto *registry=wl_display_get_registry(display);
    if (!registry) return false;
    LayerShellGlobalProbe probe;
    wl_registry_add_listener(registry,&registryListener,&probe);
    const bool ok=wl_display_roundtrip(display)>=0;
    wl_registry_destroy(registry);
    return ok && probe.layerShell;
}
#endif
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
    void testStartPlacementReceiver() { startPlacementReceiver(); }
    bool testPlacementReceiverStarted() const { return placementBus_ && placementBus_->started(); }
#endif
#endif
    // The external opener handles validated user-clicked http/https anchors.
    // The navigation handler receives a structured `navigate` request when the
    // user clicks an internal electronic-dictionary anchor (an A href inside
    // the ATOK markup). Returns false when the handler declines the request.
    using NavigationHandler = std::function<bool(const QJsonObject &)>;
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
        connect(text_,&QTextBrowser::anchorClicked,this,[this](const QUrl &url){
            if(url.scheme()==QStringLiteral("atok-sound")) { playSoundLink(url); return; }
            openRenderedLink(url);
        });
        connect(tabs_,&QTabBar::currentChanged,this,[this](int index){
            // A notification-driven selection must not abandon an in-flight
            // traversal or stop its audio; only a real user tab change does.
            if(pendingNavigation_ && !selectingTab_) { pendingNavigation_=false; disarmNavigationTimeout(); cancelNavigationAudio(); }
            if(index>=0 && static_cast<std::size_t>(index)<contents_.size()) {
                setTabContent(static_cast<std::size_t>(index));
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
        screenWatchConnections_.append(connect(qApp,&QGuiApplication::screenAdded,this,[this](QScreen *){
            attachScreenSignals();
            updateAdjacentPlacement();
        }));
        screenWatchConnections_.append(connect(qApp,&QGuiApplication::screenRemoved,this,[this](QScreen *){
            attachScreenSignals();
            updateAdjacentPlacement();
        }));
        attachScreenSignals();
        updateAdjacentPlacement();
#endif
        hide();
    }
    explicit Viewer(QString audioExecutable) : Viewer({}, {}, std::move(audioExecutable)) {}

    // Installed only by the production helper entry point. Unit and capture
    // harnesses inject their own handler (or none), keeping the navigation
    // feature optional and fail-graceful.
    void setNavigationHandler(NavigationHandler handler) { navigationHandler_=std::move(handler); }
    void setPlacementPane(QString pane) { placementPane_=std::move(pane); }
    void stopAudio() { audioPlayer_.stop(); audioChunks_.clear(); audioReservedBytes_=0; }
    void hide() {
        cancelFirstShow();
        QWidget::hide();
    }

    bool message(const QJsonObject &o) {
        auto reject=[this]() { audioPlayer_.stop(); audioChunks_.clear(); audioReservedBytes_=0; hide(); return false; };
        const auto actionValue=o.value("action");
        if (!actionValue.isString()) return reject();
        const auto action=actionValue.toString();
        const auto version=o.value("version");
        if (!version.isDouble() || version.toDouble()!=1.0) return reject();
        const auto identityValue=o.value("identity");
        if (!identityValue.isObject()) return reject();
        const auto identity=identityValue.toObject();
        double session=0,context=0,generation=0,ordinal=0;
        if (!integerField(identity,"session",std::numeric_limits<std::uint32_t>::max(),session) ||
            !integerField(identity,"contextGeneration",maxJsonInteger,context) ||
            !integerField(identity,"compositionGeneration",maxJsonInteger,generation) ||
            !integerField(identity,"ordinal",std::numeric_limits<std::uint32_t>::max(),ordinal)) return reject();
        QString targetKind=QStringLiteral("candidate");
        if(identity.contains("targetKind") && (!identity.value("targetKind").isString() ||
            ((targetKind=identity.value("targetKind").toString())!="candidate" && targetKind!="span" && targetKind!="explain"))) return reject();
        QString identityDictionary;
        if (!boundedString(identity.value("dictionaryId"),256,256,identityDictionary)) return reject();
        if (action=="hide") {
            if (ordinal!=0) return reject();
            if (o.contains("scope")) {
                if (!o.value("scope").isString()) return reject();
                const auto scope=o.value("scope").toString();
                if (scope!="detail" && scope!="explain") return reject();
                if((scope=="explain" && (identityDictionary!=QStringLiteral("explain") ||
                                          targetKind!=QStringLiteral("explain"))) ||
                   (scope=="detail" && (identityDictionary==QStringLiteral("explain") ||
                                         targetKind==QStringLiteral("explain")))) return true;
                if (context<contextGeneration_ ||
                    ((session!=contextSession_ || context!=contextGeneration_) &&
                     !(contextGeneration_<0 && session==displaySession_ && context==displayContext_))) return true;
                if(contextGeneration_<0) { contextSession_=session; contextGeneration_=context; }
                double &last=scope=="explain" ? explainGeneration_ : detailGeneration_;
                double &dead=scope=="explain" ? explainTombstone_ : detailTombstone_;
                // A hide belongs to its own producer's generation stream.
                // In particular, do not let an older hide erase a newer
                // snapshot (or compare an explanation to the detail stream).
                if(generation<last) return true;
                last=std::max(last,generation); dead=std::max(dead,generation);
                if(scope=="detail") {
                    audioPlayer_.stop();
                    audioChunks_.clear(); audioReservedBytes_=0;
                    pendingNavigation_=false;
                    disarmNavigationTimeout();
                    cancelNavigationAudio();
                    // A detail snapshot may contain several tabs (for example
                    // homonym plus electronic dictionaries). Remove the whole
                    // scope, not just its identity tab, while leaving explain
                    // tabs and their selected content intact.
                    const auto ids=detailTabs_.ids;
                    detailTabs_={};
                    for(auto it=ids.crbegin();it!=ids.crend();++it) clearScopedTab(*it);
                    return true;
                }
                // Remove only the explanation group's tabs. The detail group
                // may have advanced independently since this explanation.
                const auto explanation=std::find(ids_.begin(),ids_.end(),QStringLiteral("explain"));
                if (explanation==ids_.end()) return true;
                const auto index=static_cast<std::size_t>(explanation-ids_.begin());
                if (index>=contents_.size() || index>=static_cast<std::size_t>(fullTitles_.size()) || index>=tabRevisions_.size() ||
                    index>=sounds_.size() || index>=links_.size() || index>=images_.size() || index>=copyRegions_.size()) return true;
                ids_.erase(ids_.begin()+static_cast<std::ptrdiff_t>(index));
                explainTabs_={};
                contents_.erase(contents_.begin()+static_cast<std::ptrdiff_t>(index));
                fullTitles_.removeAt(static_cast<qsizetype>(index));
                tabRevisions_.erase(tabRevisions_.begin()+static_cast<std::ptrdiff_t>(index));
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
                return true;
            }
            if (generation>=generation_) {
                generation_=std::max(generation_,generation);
                // A close boundary invalidates any outstanding traversal so a
                // late navigation response cannot resurrect the window.
                pendingNavigation_=false;
                disarmNavigationTimeout();
                clearMiss();
                audioPlayer_.stop(); audioChunks_.clear(); audioReservedBytes_=0;
                traceIdentity("hide","action",session,context,generation,ordinal,isVisible()?1:0,0);
                hide();
            }
            return true;
        }
        if(action=="stop-audio") {
            if(session==displaySession_ && context==displayContext_ && generation==displayGeneration_ &&
               ordinal==displayOrdinal_ && identityDictionary==displayDictionary_ && targetKind==displayTargetKind_) {
                audioPlayer_.stop();
                for(auto it=audioChunks_.begin();it!=audioChunks_.end();) {
                    if(it->first.s==session && it->first.c==context && it->first.g==generation &&
                       it->first.o==ordinal && it->first.target==targetKind &&
                       it->first.identityDictionary==identityDictionary) {
                        audioReservedBytes_-=it->second.total;
                        it=audioChunks_.erase(it);
                    } else ++it;
                }
            }
            return true;
        }
        if(action=="audio-chunk") {
            QString outer;
            if(!boundedString(o.value("dictionaryId"),256,256,outer) ||
               !QRegularExpression(QStringLiteral("^electronic:(0|[1-9][0-9]*)$")).match(outer).hasMatch()) return reject();
            if(!acceptAudioChunk(o,identity,session,context,generation,ordinal,targetKind,identityDictionary,outer)) return reject();
            return true;
        }
        if(action=="next") {
            if(targetKind==QStringLiteral("explain")) return true;
            if(session==displaySession_ && context==displayContext_ && generation==displayGeneration_ &&
               ordinal==displayOrdinal_ && identityDictionary==displayDictionary_ && targetKind==displayTargetKind_ && isVisible() && tabs_->count()>0) {
                const bool scopedGroups=!detailTabs_.ids.empty() || !explainTabs_.ids.empty();
                if(scopedGroups) {
                    // PAGE belongs to the detail producer; never wrap into the
                    // independent explanation tab.
                    if(detailTabs_.ids.empty()) return true;
                    const int count=static_cast<int>(detailTabs_.ids.size());
                    const int current=tabs_->currentIndex();
                    tabs_->setCurrentIndex(current>=0 && current<count ? (current+1)%count : 0);
                } else {
                    tabs_->setCurrentIndex((tabs_->currentIndex()+1)%tabs_->count());
                }
            }
            return true;
        }
        if(action=="select") {
            if(!o.value("scope").isString()) return reject();
            const auto scope=o.value("scope").toString();
            if(scope!="detail" && scope!="explain") return reject();
            int family=0;
            if(o.contains("family")) {
                const auto value=o.value("family");
                if(!value.isDouble() || (value.toDouble()!=1.0 && value.toDouble()!=2.0)) return reject();
                family=static_cast<int>(value.toDouble());
            }
            QString targetDictionaryId;
            if(o.contains("targetDictionaryId") &&
               !boundedString(o.value("targetDictionaryId"),256,256,targetDictionaryId)) return reject();
            if(scope=="explain") {
                if(family || !targetDictionaryId.isEmpty()) return reject();
                if(identityDictionary!=QStringLiteral("explain") || targetKind!=QStringLiteral("explain") || ordinal!=0) return reject();
                if(explainTabs_.ids.empty()) return true;
                if(contextGeneration_<0 || context<contextGeneration_ || session!=contextSession_ ||
                   context!=contextGeneration_ || generation!=explainGeneration_ || generation<=explainTombstone_) return true;
                const auto found=std::find(ids_.begin(),ids_.end(),QStringLiteral("explain"));
                if(found==ids_.end()) return true;
                selectTabWithoutTraversalCancel(static_cast<int>(found-ids_.begin()));
                return true;
            }
            if(identityDictionary==QStringLiteral("explain") || targetKind==QStringLiteral("explain")) return reject();
            if(detailTabs_.ids.empty()) return true;
            // A select belongs to exactly the detail snapshot that is still
            // displayed. A stale generation/ordinal/identity is a safe no-op.
            if(contextGeneration_<0 || context<contextGeneration_ || session!=displaySession_ ||
               context!=displayContext_ || generation!=displayGeneration_ || ordinal!=displayOrdinal_ ||
               generation<=detailTombstone_ || identityDictionary!=displayDictionary_ ||
               targetKind!=displayTargetKind_) return true;
            const auto index=detailSelectIndex(family,targetDictionaryId);
            if(index<0) return true;
            selectTabWithoutTraversalCancel(index);
            return true;
        }
        if(action=="navigation") return navigationResult(o);
        if (action!="display") return reject();
        const bool currentSpan=targetKind==QStringLiteral("span");
        const bool explainPane=targetKind==QStringLiteral("explain");
        const bool scoped=o.contains("scope");
        QString scope;
        bool staleContext=false;
        if(scoped) {
            if(!o.value("scope").isString()) return reject();
            scope=o.value("scope").toString();
            if((scope!="detail" && scope!="explain") || (scope=="explain")!=explainPane) return reject();
            staleContext=context<contextGeneration_;
        }
        if(session==0 || (!currentSpan && !explainPane && ordinal==0) ||
           ((currentSpan || explainPane) && ordinal!=0) || identityDictionary.isEmpty()) return reject();
        const auto tokenValue=o.value("token");
        if (!tokenValue.isString() || tokenValue.toString().isEmpty()) return reject();
        const auto displayToken=tokenValue.toString();
        const auto formatValue=o.value("format");
        if (!formatValue.isString()) return reject();
        const auto format=formatValue.toString();
        if (format!="plain" && format!="atok" && format!="explain") return reject();
        // Explanations may now be one tab in the regular dictionary viewer.
        // The legacy explain target remains accepted while callers migrate.
        if (explainPane && (ordinal!=0 || identityDictionary!=QStringLiteral("explain") || format!="explain")) return reject();
        if (!explainPane && format=="explain") return reject();
        QString kind,heading;
        if (!boundedString(o.value("kind"),1024,256,kind) || !boundedString(o.value("heading"),4096,1024,heading)) return reject();
        const auto arrayValue=o.value("dictionaries");
        if (!arrayValue.isArray()) return reject();
        const auto dictionaries=arrayValue.toArray();
        if (dictionaries.isEmpty() || dictionaries.size()>11) return reject();
        QStringList names;
        std::vector<QString> builtContents;
        std::vector<std::vector<atok::detail::Link>> builtLinks;
        std::vector<QVector<DecodedImage>> builtImages;
        std::vector<std::vector<atok::detail::CopyRegion>> builtCopyRegions;
        std::vector<std::uint64_t> builtRevisions;
        std::vector<std::vector<atok::detail::Sound>> builtSounds;
        std::vector<QString> ids;
        auto nextRevision=renderSerial_;
        bool identityDictionaryFound=false;
        try {
            for (const auto &entry : dictionaries) {
                if (!entry.isObject()) return reject();
                const auto d=entry.toObject();
                QString id,name,body;
                 QString entryFormat=format=="explain" ?
                     (d.value("id").toString()==QStringLiteral("explain") ? QStringLiteral("explain") : QStringLiteral("plain")) : format;
                 if(d.contains("format") && (!d.value("format").isString() ||
                    ((entryFormat=d.value("format").toString())!="plain" && entryFormat!="atok" && entryFormat!="explain"))) return reject();
                if (!boundedString(d.value("id"),256,256,id) || id.isEmpty() ||
                    !boundedString(d.value("name"),1024,256,name) || name.isEmpty() ||
                    !boundedString(d.value("body"),262144,262144,body)) return reject();
                if (entryFormat=="explain" && (id!=QStringLiteral("explain") || d.contains("resources") || d.contains("sections"))) return reject();
                if (ids.end()!=std::find(ids.begin(),ids.end(),id)) return reject();
                ids.push_back(id); names.push_back(name);
                const auto revision=++nextRevision;
                builtRevisions.push_back(revision);
                if(id==identityDictionary) identityDictionaryFound=true;
                std::string html;
                std::vector<atok::detail::MarkupResource> resources;
                if(!parseResources(d.value("resources"),resources)) return reject();
                for(const auto &entry:audioChunks_) {
                    const auto &assembly=entry.second;
                    if(assembly.identitySession==session && assembly.identityContext==context && assembly.identityGeneration==generation &&
                        assembly.identityOrdinal==ordinal && assembly.identityTarget==targetKind && assembly.identityDictionary==identityDictionary && assembly.requestToken.isEmpty() &&
                       assembly.dictionary==id && assembly.token==displayToken) {
                        bool attached=false;
                        if(assembly.data.size()==assembly.total) for(auto &resource:resources) {
                            if(resource.type==3 && resource.key==assembly.key && resource.format==assembly.format && resource.data.empty()) {
                                resource.data=assembly.data; attached=true; break;
                            }
                        }
                        if(!attached) return reject();
                    }
                }
                QVector<DecodedImage> images;
                if (d.contains("sections")) {
                    if (id!="homonym" || entryFormat!="plain" || !d.value("sections").isArray()) return reject();
                    const auto sections=d.value("sections").toArray();
                    if (sections.isEmpty() || sections.size()>ATOK_HOMONYM_MAX) return reject();
                    std::size_t aggregateBytes=0;
                    html.reserve(static_cast<std::size_t>(body.size())*3+128);
                    bool first=true;
                    for (const auto &sectionValue : sections) {
                        if (!sectionValue.isObject()) return reject();
                        const auto section=sectionValue.toObject();
                        QString sectionHeading,sectionBody;
                        if (!boundedString(section.value("heading"),4096,1024,sectionHeading) || sectionHeading.isEmpty() ||
                            !boundedString(section.value("body"),131072,32768,sectionBody) || sectionBody.isEmpty()) return reject();
                        aggregateBytes+=static_cast<std::size_t>(sectionHeading.toUtf8().size())+
                            static_cast<std::size_t>(sectionBody.toUtf8().size());
                        if (aggregateBytes>262144) return reject();
                        if (!first) html+="<hr>";
                        first=false;
                        html+="<div style=\"font-weight: bold; white-space: pre-wrap\">"+
                            sectionHeading.toHtmlEscaped().toUtf8().toStdString()+"</div>";
                        html+="<div style=\"white-space: pre-wrap\">"+
                            sectionBody.toHtmlEscaped().toUtf8().toStdString()+"</div>";
                    }
                }
                if (entryFormat=="explain") {
                    if (!d.value("lines").isArray()) return reject();
                    const auto lines=d.value("lines").toArray();
                    if(lines.isEmpty() || lines.size()>16) return reject();
                    std::size_t aggregate=0;
                    for(const auto &lineValue:lines) {
                        if(!lineValue.isObject()) return reject();
                        const auto line=lineValue.toObject();
                        double lineType=0;
                        QString text,spans;
                        if(!integerField(line,"type",UINT32_MAX,lineType) ||
                           (lineType!=0 && lineType!=2 && lineType!=3 && lineType!=4) ||
                           !boundedString(line.value("text"),32768,4096,text) || text.isEmpty() ||
                           !boundedString(line.value("spans"),32768,4096,spans) || spans.size()!=text.size()) return reject();
                        aggregate+=static_cast<std::size_t>(text.toUtf8().size()+spans.toUtf8().size());
                        if(aggregate>262144) return reject();
                        for(qsizetype unit=0;unit<spans.size();++unit) {
                            const auto flag=spans[unit];
                            if(flag!=QLatin1Char('0') && flag!=QLatin1Char('1')) return reject();
                            if(text[unit].isHighSurrogate() && (unit+1>=text.size() || !text[unit+1].isLowSurrogate())) return reject();
                            if(text[unit].isLowSurrogate() && (unit==0 || !text[unit-1].isHighSurrogate())) return reject();
                        }
                        if(!html.empty()) html+="<br>";
                        const char *style=lineType==2 ? "font-weight: bold;" :
                            lineType==3 ? "margin-left: 1em;" : lineType==4 ? "font-size: smaller;" : "";
                        html+="<div style=\"white-space: pre-wrap;"+std::string(style)+"\">";
                        for(qsizetype unit=0;unit<text.size();) {
                            qsizetype end=unit+1;
                            const bool pair=text[unit].isHighSurrogate() && end<text.size() && text[end].isLowSurrogate();
                            if(pair) ++end;
                            const bool underline=spans[unit]==QLatin1Char('1');
                            if(pair && spans[unit+1]!=spans[unit]) return reject();
                            if(underline) html+="<span style=\"text-decoration: underline\">";
                            html+=text.mid(unit,end-unit).toHtmlEscaped().toUtf8().toStdString();
                            if(underline) html+="</span>";
                            unit=end;
                        }
                        html+="</div>";
                    }
                }
                if (!d.contains("sections") && entryFormat=="plain") html=plainHtml(body);
                std::vector<atok::detail::Link> renderedLinks;
                std::vector<atok::detail::CopyRegion> renderedCopyRegions;
                if (!d.contains("sections") && entryFormat=="atok") {
                    auto rendered=renderAtokEntry(body,resources,static_cast<std::uint64_t>(generation),
                                                  revision,ids.size()-1);
                    images=decodeImages(rendered.images);
                    replaceBrokenImageTags(rendered.html,images,static_cast<std::uint64_t>(generation),
                                           revision,ids.size()-1);
                    html=rendered.html.toUtf8().toStdString();
                    renderedLinks=std::move(rendered.links);
                    renderedCopyRegions=std::move(rendered.copyRegions);
                    builtSounds.push_back(std::move(rendered.sounds));
                } else builtSounds.emplace_back();
                builtContents.push_back(QString::fromUtf8(html.data(),static_cast<qsizetype>(html.size())));
                builtLinks.push_back(std::move(renderedLinks));
                builtImages.push_back(std::move(images));
                builtCopyRegions.push_back(std::move(renderedCopyRegions));
            }
        } catch (...) { return reject(); }
        if(!identityDictionaryFound) return reject();
        if(scoped) {
            if(staleContext) return true;
            if(session!=contextSession_ || context!=contextGeneration_) {
                contextSession_=session; contextGeneration_=context;
                detailGeneration_=explainGeneration_=detailTombstone_=explainTombstone_=0;
                clearContentForContext();
            }
            const double last=scope=="explain" ? explainGeneration_ : detailGeneration_;
            const double tomb=scope=="explain" ? explainTombstone_ : detailTombstone_;
            if(generation<=last || generation<=tomb) return true;
        }
        // A valid stale show is a successful no-op: keep current contents visible.
        if(!scoped && generation<=generation_) return true;
        if(!scoped || scope==QStringLiteral("detail")) audioPlayer_.stop();
        if(!scoped || scope==QStringLiteral("detail")) for(auto it=audioChunks_.begin();it!=audioChunks_.end();) {
            if(it->second.identitySession==session && it->second.identityContext==context &&
               it->second.identityGeneration==generation && it->second.identityOrdinal==ordinal &&
               it->second.identityTarget==targetKind && it->second.identityDictionary==identityDictionary &&
               it->second.token==displayToken) {
                if(std::find(ids.begin(),ids.end(),it->second.dictionary)==ids.end()) return reject();
                audioReservedBytes_-=it->second.total;
                it=audioChunks_.erase(it);
                continue;
            }
            if(it->first.g!=generation || it->first.s!=session || it->first.c!=context || it->first.o!=ordinal ||
               it->first.target!=targetKind || it->first.identityDictionary!=identityDictionary || it->first.t!=displayToken) {
                audioReservedBytes_-=it->second.total; it=audioChunks_.erase(it);
            } else ++it;
        }
        // In the experimental layer-shell build, a compositor without the
        // layer-shell global gets no window at all rather than a silent
        // xdg-toplevel that could take keyboard focus.
        if(backend_==Backend::LayerUnavailable) {
            hide();
            traceIdentity("display","layer_unavailable",session,context,generation,ordinal,0,0);
            return true;
        }
        const bool wasVisible=isVisible();
        // Scoped producers own independent tab groups. Replace just the
        // producer's snapshot, then compose detail before explanation. Keep
        // the legacy single-frame path untouched.
        const auto selectedId = tabs_->currentIndex() >= 0 &&
            static_cast<std::size_t>(tabs_->currentIndex()) < ids_.size()
            ? ids_[static_cast<std::size_t>(tabs_->currentIndex())] : QString();
        if(scoped) {
            ScopedTabs snapshot;
            snapshot.ids=ids; snapshot.titles=names;
            snapshot.contents=std::move(builtContents); snapshot.links=std::move(builtLinks);
            snapshot.images=std::move(builtImages); snapshot.copyRegions=std::move(builtCopyRegions);
            snapshot.sounds=std::move(builtSounds); snapshot.revisions=std::move(builtRevisions);
            snapshot.heading=heading; snapshot.kind=kind;
            if(scope==QStringLiteral("detail")) detailTabs_=std::move(snapshot);
            else explainTabs_=std::move(snapshot);
            const auto &groups={detailTabs_,explainTabs_};
            ids_.clear(); fullTitles_.clear(); contents_.clear(); links_.clear(); images_.clear();
            copyRegions_.clear(); sounds_.clear(); tabRevisions_.clear();
            for(const auto &group:groups) {
                ids_.insert(ids_.end(),group.ids.begin(),group.ids.end());
                fullTitles_.append(group.titles);
                contents_.insert(contents_.end(),group.contents.begin(),group.contents.end());
                links_.insert(links_.end(),group.links.begin(),group.links.end());
                images_.insert(images_.end(),group.images.begin(),group.images.end());
                copyRegions_.insert(copyRegions_.end(),group.copyRegions.begin(),group.copyRegions.end());
                sounds_.insert(sounds_.end(),group.sounds.begin(),group.sounds.end());
                tabRevisions_.insert(tabRevisions_.end(),group.revisions.begin(),group.revisions.end());
            }
            names=fullTitles_;
        } else {
            detailTabs_={}; explainTabs_={};
        }
        // Commit only after the complete message validates and renders.
        if(!scoped) generation_=generation;
        else if(scope=="explain") explainGeneration_=generation;
        else {
            // The shared viewer still has one active detail traversal stream.
            // Explanation snapshots are independent and must not perturb it;
            // advancing detail invalidates its previous links/responses.
            generation_=generation;
            detailGeneration_=generation;
        }
        renderSerial_=nextRevision;
        if(!scoped) {
            tabRevisions_=std::move(builtRevisions); contents_=std::move(builtContents);
            sounds_=std::move(builtSounds); links_=std::move(builtLinks); images_=std::move(builtImages);
            copyRegions_=std::move(builtCopyRegions); fullTitles_=names; ids_=ids;
        }
        while (tabs_->count()>0) tabs_->removeTab(tabs_->count()-1);
        for (const auto &name : names) {
            const int tab=tabs_->addTab(name);
            tabs_->setTabToolTip(tab,name);
        }
        static_cast<CompactTabBar *>(tabs_)->setFullTitles(names);
        auto selected=std::find(ids_.begin(),ids_.end(),selectedId);
        const auto identityIndex=scoped && selected!=ids_.end() ? static_cast<int>(selected-ids_.begin()) :
            static_cast<int>(std::find(ids_.begin(),ids_.end(),identityDictionary)-ids_.begin());
        tabs_->setCurrentIndex(identityIndex);
        tabs_->setVisible(names.size()>1);
        if(!scoped || scope==QStringLiteral("detail")) {
            displaySession_=session; displayContext_=context; displayGeneration_=generation;
            displayOrdinal_=ordinal; displayDictionary_=identityDictionary; displayTargetKind_=targetKind;
            displayToken_=displayToken;
            pendingNavigation_=false;
            disarmNavigationTimeout();
        }
        clearMiss();
        kind_->setText(fullTitles_[identityIndex]); heading_->setText(heading); setTabContent(static_cast<std::size_t>(identityIndex));
        // An already visible passive viewer only changes its contents. Showing
        // (and especially raising) on every update can make the compositor
        // reconsider focus; the first display or a re-show after close is the
        // only path that maps the window.
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        if(!wasVisible) {
            // A new display boundary is a deliberate diagnostic sample, even
            // when the same placement was last observed earlier in this
            // helper's lifetime. Subsequent unchanged geometry remains deduped.
            lastPlacementTrace_.clear();
            updateAdjacentPlacement();
        }
#endif
        if(!wasVisible) {
            const bool gated=firstShowShouldGate();
            if(gated) {
                const bool newBoundary=!firstShowGate_.pending();
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
                if(newBoundary) {
                    firstShowPlacementRevision_=placementBus_ ? placementBus_->acceptedRevision() : 0;
                    firstShowBoundarySet_=true;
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
        traceIdentity("display","displayable",session,context,generation,ordinal,wasVisible?1:0,(!wasVisible && isVisible())?1:0);
        return true;
    }
private:
    bool firstShowShouldGate() const {
#if defined(ATOK_DETAIL_VIEWER_TESTING) && ATOK_DETAIL_VIEWER_TESTING
        if(testPlacementApply_) return true;
#endif
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        return layerShell_ && backend_==Backend::Layer && placementBus_ && placementBus_->started();
#else
        return false;
#endif
    }
    void cancelFirstShow() {
        firstShowGate_.cancel();
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        firstShowBoundarySet_=false;
#endif
        if(firstShowTimer_) firstShowTimer_->stop();
    }
    void refreshAndReleaseFirstShow() {
        if(!firstShowGate_.pending()) return;
        bool placed=false;
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        bool freshAccepted=false;
#endif
#if defined(ATOK_DETAIL_VIEWER_TESTING) && ATOK_DETAIL_VIEWER_TESTING
        if(testPlacementApply_) placed=testPlacementApply_();
        else
#endif
        {
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
            updateAdjacentPlacement();
            freshAccepted=placementBus_ && placementBus_->acceptedRevision()>firstShowPlacementRevision_;
            placed=placementApplied_ && freshAccepted;
#endif
        }
        if(firstShowGate_.takeReady(static_cast<std::uint64_t>(firstShowClock_.elapsed()),placed)) {
            firstShowTimer_->stop();
            show();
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
        auto find=[&](const QString &id) {
            const auto found=std::find(ids.begin(),ids.end(),id);
            return found==ids.end() ? -1 : static_cast<int>(found-ids.begin());
        };
        if(family==1) return find(QStringLiteral("homonym"));
        if(!targetDictionaryId.isEmpty()) {
            const auto found=find(targetDictionaryId);
            if(found>=0) return found;
        }
        const int current=tabs_->currentIndex();
        if(current>=0 && current<static_cast<int>(ids.size()) && ids[static_cast<std::size_t>(current)]!=QStringLiteral("homonym"))
            return current;
        for(std::size_t i=0;i<ids.size();++i) if(ids[i]!=QStringLiteral("homonym")) return static_cast<int>(i);
        return ids.empty() ? -1 : 0;
    }
    void setTabContent(std::size_t index) {
        if(index>=contents_.size() || index>=images_.size()) return;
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
            for(const char *edge:{"start","end"}) {
                const QString anchor=QStringLiteral("<a name=\"")+prefix+
                    QString::fromUtf8(region.marker.data()+std::string("atok-copy:").size(),
                        static_cast<qsizetype>(region.marker.size()-std::string("atok-copy:").size()))+
                    QLatin1Char(':')+QLatin1String(edge)+QStringLiteral("\"></a>");
                html.replace(anchor,QStringLiteral("<span>")+boundaryToken(region,edge)+QStringLiteral("</span>"));
            }
        }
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
    bool acceptAudioChunk(const QJsonObject &o,const QJsonObject &,double session,double context,double generation,double ordinal,const QString &target,const QString &identityDictionary,const QString &dictionary) {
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
        for (const auto unit : word) {
            const auto c=unit.unicode();
            if (c<0x20 || c==0x7f || c=='\\' || c==':' || c=='/') return;
        }
        if(pendingNavigation_) { pendingNavigation_=false; disarmNavigationTimeout(); cancelNavigationAudio(); }
        const QJsonObject identity{{"session",displaySession_},{"contextGeneration",displayContext_},
            {"compositionGeneration",displayGeneration_},{"ordinal",displayOrdinal_},
            {"dictionaryId",ids_[static_cast<std::size_t>(current)]}};
        const auto requestToken=QStringLiteral("nav-%1").arg(++navigationSerial_);
        const QJsonObject action{{"version",1},{"action",QStringLiteral("navigate")},{"token",displayToken_},
            {"requestToken",requestToken},{"identity",identity},{"word",word}};
        if (!navigationHandler_(action)) return;
        pendingNavigation_=true;
        navToken_=displayToken_; navRequestToken_=requestToken; navWord_=word;
        navSession_=displaySession_; navContext_=displayContext_;
        navGeneration_=displayGeneration_; navOrdinal_=displayOrdinal_;
        navDictionary_=ids_[static_cast<std::size_t>(current)];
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
        if (!pendingNavigation_ || !isVisible() || generation_!=navGeneration_ ||
            session!=navSession_ || context!=navContext_ || generation!=navGeneration_ || ordinal!=navOrdinal_ ||
            identityDictionary!=navDictionary_ || token!=navToken_ ||
            requestToken!=navRequestToken_ || word!=navWord_) return true;
        disarmNavigationTimeout();
        pendingNavigation_=false;
        // An engine-side cancellation (worker error or rejected traversal) is
        // deliberately not a miss: clear only the pending action and keep the
        // previously shown body/title untouched.
        const auto cancelValue=o.value("cancel");
        if (cancelValue.isBool() && cancelValue.toBool()) { cancelNavigationAudio(); return true; }
        if (missValue.toBool()) { cancelNavigationAudio(); showMiss(); return true; }
        const auto dictionaryValue=o.value("dictionary");
        if (!dictionaryValue.isObject()) { cancelNavigationAudio(); return true; }
        const auto dictionary=dictionaryValue.toObject();
        QString id,name,body,format;
        if (!boundedString(dictionary.value("id"),256,256,id) || id.isEmpty() ||
            !boundedString(dictionary.value("name"),1024,256,name) || name.isEmpty() ||
            !boundedString(dictionary.value("body"),262144,262144,body) ||
            !boundedString(dictionary.value("format"),32,32,format) || format!=QStringLiteral("atok")) { cancelNavigationAudio(); return true; }
        int index=-1;
        for (std::size_t i=0;i<ids_.size();++i) if (ids_[i]==id) { index=static_cast<int>(i); break; }
        const bool append=index<0;
        if (append && ids_.size()>=11) { cancelNavigationAudio(); return true; }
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
                for(std::size_t i=0;i<ids_.size();++i) if(ids_[i]==id) sounds_[i].clear();
                return true;
            }
            revision=++renderSerial_;
            rendered=renderAtokEntry(body,resources,static_cast<std::uint64_t>(generation_),
                revision,append?ids_.size():static_cast<std::size_t>(index));
            decodedImages=decodeImages(rendered.images);
            replaceBrokenImageTags(rendered.html,decodedImages,static_cast<std::uint64_t>(generation_),
                revision,append?ids_.size():static_cast<std::size_t>(index));
        } catch (...) { cancelNavigationAudio(); return true; }
        if (append) {
            index=static_cast<int>(ids_.size());
            ids_.push_back(id); fullTitles_.append(name); contents_.push_back(QString()); links_.emplace_back(); images_.emplace_back(); copyRegions_.emplace_back(); sounds_.emplace_back();
            tabRevisions_.push_back(revision);
            const int tab=tabs_->addTab(name);
            tabs_->setTabToolTip(tab,name);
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
        // Only the resolved dictionary identity changes; the candidate
        // heading, homonym sections and window geometry stay untouched.
        displayDictionary_=id;
        kind_->setText(name);
        setTabContent(static_cast<std::size_t>(index));
        setWindowTitle(name);
        clearMiss();
        return true;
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
        auto bus=std::make_unique<atok::detail::PlacementBus>(placementPane_,this);
        bus->setChangeHandler([this]{ updateAdjacentPlacement(); });
        bus->setAcceptedHandler([this]{ refreshAndReleaseFirstShow(); });
        QString error;
        if (!bus->start(&error)) {
            tracePlacement("fixed","bus-unavailable",false,QPointF(12,12),0,nullptr,nullptr,
                           QSizeF(width(),height()));
            return;
        }
        placementBus_=std::move(bus);
        if (backend_==Backend::Layer && qGuiApp->platformName().contains(QStringLiteral("wayland"))) {
            placementScript_=std::make_unique<atok::detail::PlacementScript>(placementPane_,this);
            placementScript_->start();
        }
    }
    void attachScreenSignals() {
        for (const auto &connection : screenConnections_) disconnect(connection);
        screenConnections_.clear();
        for (QScreen *screen : QGuiApplication::screens()) {
            if (!screen) continue;
            screenConnections_.append(connect(screen,&QScreen::geometryChanged,this,
                [this]{ updateAdjacentPlacement(); }));
            screenConnections_.append(connect(screen,&QScreen::availableGeometryChanged,this,
                [this]{ updateAdjacentPlacement(); }));
        }
    }
    void updateAdjacentPlacement() {
        if (!layerShell_ || backend_!=Backend::Layer || placementUpdating_) return;
        // Applying margins can cause a configure/resize; do not recurse.
        QScopedValueRollback<bool> guard(placementUpdating_, true);
        auto *shell=LayerShellQt::Window::get(windowHandle());
        if (!shell) return;
        bool placed=false;
        QPointF local(12,12);
        const char *reason="no-lease";
        const bool leaseAfterBoundary=!firstShowBoundarySet_ ||
            (placementBus_ && placementBus_->acceptedRevision()>firstShowPlacementRevision_);
        const auto candidate=placementBus_ && leaseAfterBoundary ? placementBus_->current() : std::nullopt;
        const std::uint32_t windowId=candidate && placementBus_
            ? placementBus_->currentWindowId().value_or(0) : 0;
        const auto screens=QGuiApplication::screens();
        QRectF workArea;
        bool haveWorkArea=false;
        if (screens.size()==1 && screens.first()) {
            workArea=screens.first()->availableGeometry();
            haveWorkArea=true;
        }
        if (candidate && screens.size()!=1) {
            // Multiple outputs are not implemented or verified: stay at the
            // conservative fixed position rather than guessing an output.
            reason="multiple-screens";
        } else if (candidate && haveWorkArea) {
            const QRectF bounds=workArea;
            const auto target=detailLocalPlacement(*candidate,bounds,
                QSizeF(width(),height()),screens.first()->geometry().topLeft());
            if (target) {
                placed=true;
                local=*target;
                reason="lease";
            } else {
                reason="no-fit";
            }
        }
        // Apply and request a normal Qt repaint/commit only when the effective
        // placement changes. Heartbeats with the same geometry do nothing.
        if (placed!=placementApplied_ || (placed && local!=placementLocal_)) {
            applyDetailLayerPlacementSettings(shell,placed,local);
            if (auto *handle=windowHandle()) handle->requestUpdate();
            placementApplied_=placed;
            if (placed) placementLocal_=local;
        }
        tracePlacement(placed?"adjacent":"fixed",reason,placed,local,windowId,
                       candidate ? &*candidate : nullptr,
                       haveWorkArea ? &workArea : nullptr,QSizeF(width(),height()));
    }
    // Metadata-only trace: fixed classifications plus bounded numeric geometry.
    // It never records content, titles, classes, PIDs, bus names, environment
    // values, exception text or raw JSON. Identical snapshots are suppressed,
    // while a changed anonymous id or source rectangle is still recorded even
    // when the resulting margin is unchanged.
    void tracePlacement(const char *status,const char *reason,bool placed,const QPointF &local,
                        std::uint32_t windowId,const QRectF *candidate,
                        const QRectF *workArea,const QSizeF &viewerSize) {
        if (!traceEnabled_) return;
        auto finite=[](double value) { return std::isfinite(value) ? value : 0.0; };
        const double marginX=finite(placed?local.x():12.0);
        const double marginY=finite(placed?local.y():12.0);
        char line[1024];
        std::snprintf(line,sizeof line,
            "ATOK detail component=viewer event=placement status=%s reason=%s backend=%s source=kwin "
            "window_id=%u candidate_x=%.2f candidate_y=%.2f candidate_width=%.2f candidate_height=%.2f "
            "work_x=%.2f work_y=%.2f work_width=%.2f work_height=%.2f "
            "viewer_width=%.2f viewer_height=%.2f margin_x=%.2f margin_y=%.2f\n",
            status,reason,backendName(),static_cast<unsigned>(windowId),
            candidate?finite(candidate->x()):0.0,candidate?finite(candidate->y()):0.0,
            candidate?finite(candidate->width()):0.0,candidate?finite(candidate->height()):0.0,
            workArea?finite(workArea->x()):0.0,workArea?finite(workArea->y()):0.0,
            workArea?finite(workArea->width()):0.0,workArea?finite(workArea->height()):0.0,
            finite(viewerSize.width()),finite(viewerSize.height()),marginX,marginY);
        const QString key=QString::fromLatin1(line);
        if (lastPlacementTrace_==key) return;
        lastPlacementTrace_=key;
        std::fputs(line,stderr);
        std::fflush(stderr);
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
        QStringList titles;
        std::vector<std::vector<atok::detail::Link>> links;
        std::vector<QVector<DecodedImage>> images;
        std::vector<std::vector<atok::detail::CopyRegion>> copyRegions;
        std::vector<std::vector<atok::detail::Sound>> sounds;
        std::vector<std::uint64_t> revisions;
        QString heading,kind;
    };
    void clearScopedTab(const QString &id) {
        auto found=std::find(ids_.begin(),ids_.end(),id);
        if(found==ids_.end()) return;
        const auto i=static_cast<std::size_t>(found-ids_.begin());
        ids_.erase(found); contents_.erase(contents_.begin()+static_cast<std::ptrdiff_t>(i));
        fullTitles_.removeAt(static_cast<qsizetype>(i)); tabRevisions_.erase(tabRevisions_.begin()+static_cast<std::ptrdiff_t>(i));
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
        while(tabs_->count()) tabs_->removeTab(tabs_->count()-1);
        tabs_->hide(); hide();
    }
    enum class Backend { Offscreen, Xcb, Layer, QtToplevel, LayerUnavailable };
    const char *backendName() const {
        switch (backend_) {
        case Backend::Offscreen: return "offscreen";
        case Backend::Xcb: return "xcb";
        case Backend::Layer: return "layer";
        case Backend::LayerUnavailable: return "layer-unavailable";
        case Backend::QtToplevel: break;
        }
        return "qt-toplevel";
    }
    void configureBackend() {
        const QString platform=QGuiApplication::platformName();
        if (platform==QStringLiteral("offscreen")) {
            backend_=Backend::Offscreen;
        } else if (platform==QStringLiteral("xcb")) {
            backend_=Backend::Xcb;
        } else if (platform==QStringLiteral("wayland")) {
#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
            layerProtocol_=layerShellProtocolAdvertised();
            if (layerProtocol_) {
                if (!windowHandle()) (void)winId();
                if (windowHandle()) {
                    if (auto *shell=LayerShellQt::Window::get(windowHandle())) {
                        applyDetailLayerShellSettings(shell);
                        layerShell_=true;
                        backend_=Backend::Layer;
                    }
                }
            }
            if (!layerShell_) backend_=Backend::LayerUnavailable;
#else
            backend_=Backend::QtToplevel;
#endif
        } else {
            backend_=Backend::QtToplevel;
        }
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
        // Only the native-Wayland layer backend has a geometry receiver. X11,
        // offscreen and ordinary Qt toplevels keep their fixed placement.
        if (backend_==Backend::Layer) startPlacementReceiver();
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
    // Set while a notification-driven tab select is applied, so the
    // currentChanged handler does not treat it as a user navigation boundary.
    bool selectingTab_=false;
    QString displayToken_,navToken_,navRequestToken_,navWord_,navDictionary_;
    double navSession_=0,navContext_=0,navGeneration_=0,navOrdinal_=0;
    QLabel *miss_=nullptr;
    QTimer *navigationTimer_=nullptr;
    QTimer *firstShowTimer_=nullptr;
    QElapsedTimer firstShowClock_;
    atok::detail::FirstShowGate firstShowGate_;
    int firstShowTimeoutMs_=1000;
#if defined(ATOK_DETAIL_VIEWER_TESTING) && ATOK_DETAIL_VIEWER_TESTING
    std::function<bool()> testPlacementApply_;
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
#if defined(ATOK_DETAIL_KWIN_PLACEMENT) && ATOK_DETAIL_KWIN_PLACEMENT
    std::unique_ptr<atok::detail::PlacementBus> placementBus_;
    std::unique_ptr<atok::detail::PlacementScript> placementScript_;
    QVector<QMetaObject::Connection> screenConnections_;
    QVector<QMetaObject::Connection> screenWatchConnections_;
    bool placementApplied_=false;
    bool firstShowBoundarySet_=false;
    std::uint64_t firstShowPlacementRevision_=0;
    bool placementUpdating_=false;
    QPointF placementLocal_{12,12};
    QString lastPlacementTrace_;
#endif
    Backend backend_=Backend::QtToplevel;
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
