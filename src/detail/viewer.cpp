#include "detail_model.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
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
#include <fcntl.h>
#include <functional>
#include <limits>
#include <string>
#include <unistd.h>
#include <vector>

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
}

class Viewer final : public QWidget {
public:
    Viewer() {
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
            if (generation>=generation_) { generation_=std::max(generation_,generation); hide(); }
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
        // Commit only after the complete message validates and renders.
        generation_=generation;
        contents_=std::move(builtContents);
        dictionaries_->clear(); dictionaries_->addItems(names);
        // A single dictionary needs no selection; keep the combo only when the
        // schema actually carries a choice.
        dictionaries_->setVisible(names.size()>1);
        kind_->setText(kind); heading_->setText(heading); text_->setHtml(contents_.front());
        show(); raise();
        return true;
    }
protected:
    // The helper is driven by stdin and must survive a user closing the window
    // (for example with the window manager's close button). Keep the process
    // alive so the next valid display can reveal the same window again.
    void closeEvent(QCloseEvent *event) override {
        event->accept();
        hide();
    }
private:
    QLabel *heading_=nullptr,*kind_=nullptr;
    QComboBox *dictionaries_=nullptr;
    QTextBrowser *text_=nullptr;
    std::vector<QString> contents_;
    double generation_=0;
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
