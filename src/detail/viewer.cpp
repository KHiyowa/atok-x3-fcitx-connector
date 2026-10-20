#include "detail_model.h"
#include "../fcitx5/trace_flags.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QSocketNotifier>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>
#include <QVariant>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <functional>
#include <limits>
#include <string>
#include <unistd.h>
#include <vector>

#if defined(ATOK_DETAIL_LAYER_SHELL) && ATOK_DETAIL_LAYER_SHELL
#include <LayerShellQt/Window>
#include <qguiapplication_platform.h>
#include <cstring>
#include <wayland-client.h>
#endif

class SafeBrowser final : public QTextBrowser {
public:
    using QTextBrowser::QTextBrowser;
    QVariant loadResource(int, const QUrl &) override { return {}; }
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

namespace {
constexpr double maxJsonInteger=9007199254740991.0; // 2^53-1: exact IEEE-754 JSON integer range.
bool integerField(const QJsonObject &object,const char *name,double maximum,double &out) {
    const auto value=object.value(QLatin1String(name));
    if (!value.isDouble()) return false;
    out=value.toDouble();
    return std::isfinite(out) && out>=0 && out<=maximum && std::floor(out)==out;
}
bool boundedString(const QJsonValue &v,std::size_t maxBytes,std::size_t maxUnits,QString &out) {
    if (!v.isString()) return false;
    out=v.toString();
    return static_cast<std::size_t>(out.toUtf8().size())<=maxBytes && static_cast<std::size_t>(out.size())<=maxUnits;
}
std::string plainHtml(const QString &text) {
    return "<div style=\"white-space: pre-wrap\">"+text.toHtmlEscaped().toUtf8().toStdString()+"</div>";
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
    Viewer() {
        traceEnabled_=atok::diagnosticTraceFlags(std::getenv("ATOK_FCITX_TRACE_DETAIL"),nullptr).detail;
        setWindowTitle(QStringLiteral("ATOK 同音語用例"));
        resize(560,420);
        setMinimumSize(360,220);
        setWindowFlag(Qt::Tool,true);
        setWindowFlag(Qt::WindowDoesNotAcceptFocus,true);
        setAttribute(Qt::WA_ShowWithoutActivating,true);
        setFocusPolicy(Qt::NoFocus);
        auto *layout=new QVBoxLayout(this);
        heading_=new QLabel(this); kind_=new QLabel(this);
        for (auto *label : {heading_,kind_}) { label->setTextFormat(Qt::PlainText); label->setFocusPolicy(Qt::NoFocus); }
        dictionaries_=new QComboBox(this); dictionaries_->setFocusPolicy(Qt::NoFocus);
        text_=new SafeBrowser(this); text_->setFocusPolicy(Qt::NoFocus);
        text_->setOpenLinks(false); text_->setOpenExternalLinks(false);
        text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(kind_); layout->addWidget(heading_); layout->addWidget(dictionaries_); layout->addWidget(text_);
        connect(text_,&QTextBrowser::anchorClicked,this,[](const QUrl &){});
        connect(dictionaries_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int index){
            if(index>=0 && static_cast<std::size_t>(index)<contents_.size()) text_->setHtml(contents_[static_cast<std::size_t>(index)]);
        });
        configureBackend();
        hide();
    }

    bool message(const QJsonObject &o) {
        auto reject=[this]() { hide(); return false; };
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
        QString identityDictionary;
        if (!boundedString(identity.value("dictionaryId"),256,256,identityDictionary)) return reject();
        if (action=="hide") {
            if (ordinal!=0) return reject();
            if (generation>=generation_) {
                generation_=std::max(generation_,generation);
                traceIdentity("hide","action",session,context,generation,ordinal,isVisible()?1:0,0);
                hide();
            }
            return true;
        }
        if (action!="display") return reject();
        if(session==0 || ordinal==0 || identityDictionary.isEmpty()) return reject();
        const auto tokenValue=o.value("token");
        if (!tokenValue.isString() || tokenValue.toString().isEmpty()) return reject();
        const auto formatValue=o.value("format");
        if (!formatValue.isString()) return reject();
        const auto format=formatValue.toString();
        if (format!="plain" && format!="atok") return reject();
        QString kind,heading;
        if (!boundedString(o.value("kind"),1024,256,kind) || !boundedString(o.value("heading"),4096,1024,heading)) return reject();
        const auto arrayValue=o.value("dictionaries");
        if (!arrayValue.isArray()) return reject();
        const auto dictionaries=arrayValue.toArray();
        if (dictionaries.isEmpty() || dictionaries.size()>32) return reject();
        QStringList names;
        std::vector<QString> builtContents;
        std::vector<QString> ids;
        bool identityDictionaryFound=false;
        try {
            for (const auto &entry : dictionaries) {
                if (!entry.isObject()) return reject();
                const auto d=entry.toObject();
                QString id,name,body;
                if (!boundedString(d.value("id"),256,256,id) || id.isEmpty() ||
                    !boundedString(d.value("name"),1024,256,name) || name.isEmpty() ||
                    !boundedString(d.value("body"),262144,262144,body)) return reject();
                if (ids.end()!=std::find(ids.begin(),ids.end(),id)) return reject();
                ids.push_back(id); names.push_back(name);
                if(id==identityDictionary) identityDictionaryFound=true;
                std::string html;
                if (format=="plain") html=plainHtml(body);
                else html=atok::detail::renderMarkup(body.toUtf8().toStdString()).html;
                builtContents.push_back(QString::fromUtf8(html.data(),static_cast<qsizetype>(html.size())));
            }
        } catch (...) { return reject(); }
        if(!identityDictionaryFound) return reject();
        // A valid stale show is a successful no-op: keep current contents visible.
        if(generation<=generation_) return true;
        // In the experimental layer-shell build, a compositor without the
        // layer-shell global gets no window at all rather than a silent
        // xdg-toplevel that could take keyboard focus.
        if(backend_==Backend::LayerUnavailable) {
            hide();
            traceIdentity("display","layer_unavailable",session,context,generation,ordinal,0,0);
            return true;
        }
        const bool wasVisible=isVisible();
        // Commit only after the complete message validates and renders.
        generation_=generation;
        contents_=std::move(builtContents);
        dictionaries_->clear(); dictionaries_->addItems(names);
        // A single dictionary needs no selection; keep the combo only when the
        // schema actually carries a choice.
        dictionaries_->setVisible(names.size()>1);
        kind_->setText(kind); heading_->setText(heading); text_->setHtml(contents_.front());
        // An already visible passive viewer only changes its contents. Showing
        // (and especially raising) on every update can make the compositor
        // reconsider focus; the first display or a re-show after close is the
        // only path that maps the window.
        if(!wasVisible) show();
        traceIdentity("display","displayable",session,context,generation,ordinal,wasVisible?1:0,wasVisible?0:1);
        return true;
    }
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
    // The helper is driven by stdin and must survive a user closing the window
    // (for example with the window manager's close button). Keep the process
    // alive so the next valid display can reveal the same window again.
    void closeEvent(QCloseEvent *event) override {
        event->accept();
        hide();
    }
private:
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
    QComboBox *dictionaries_=nullptr;
    QTextBrowser *text_=nullptr;
    std::vector<QString> contents_;
    double generation_=0;
    bool traceEnabled_=false;
    bool layerProtocol_=false;
    bool layerShell_=false;
    Backend backend_=Backend::QtToplevel;
};

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    // Closing the detail window only hides it; stdin EOF remains the single
    // normal shutdown path for the helper.
    app.setQuitOnLastWindowClosed(false);
    Viewer viewer;
    const int flags=::fcntl(STDIN_FILENO,F_GETFL,0);
    if (flags<0 || ::fcntl(STDIN_FILENO,F_SETFL,flags|O_NONBLOCK)<0) return 2;
    FrameReader reader([&viewer](const QJsonObject &message){return viewer.message(message);});
    QSocketNotifier notifier(STDIN_FILENO,QSocketNotifier::Read);
    QObject::connect(&notifier,&QSocketNotifier::activated,&viewer,[&]{
        char buffer[4096];
        // Limit work per event-loop turn; a hot sender cannot starve Qt events.
        for (int nread=0;nread<16;++nread) {
            const auto n=::read(STDIN_FILENO,buffer,sizeof(buffer));
            if (n>0) { if (!reader.feed(QByteArray(buffer,static_cast<qsizetype>(n)))) { viewer.hide(); notifier.setEnabled(false); app.exit(2); return; } continue; }
            if (n==0) { reader.finish(); viewer.hide(); notifier.setEnabled(false); app.exit(reader.failed()?2:0); return; }
            if (errno==EINTR) { --nread; continue; }
            if (errno==EAGAIN || errno==EWOULDBLOCK) return;
            viewer.hide(); notifier.setEnabled(false); app.exit(2); return;
        }
    });
    return app.exec();
}
