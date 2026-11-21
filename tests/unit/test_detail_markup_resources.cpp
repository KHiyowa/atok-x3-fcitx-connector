#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QClipboard>
#include <QMimeData>
#include <cassert>
static QJsonObject style(int key,const QString &text){return {{"type",1},{"key",key},{"format",0},{"text",text},{"data",""}};}
int main(int argc,char **argv){
    QApplication app(argc,argv);Viewer viewer;
    auto entry=QJsonObject{{"id","electronic:0"},{"name","Synthetic arbitrary dictionary"},{"format","atok"},
        {"body","<EXT0A>large blue text</EXT0A> plain <IMG source=99 xsource1=100 xsource2=101 color=\"true\" fold=\"false\" turn=\"false\" subst=\"fallback\" />"},
         {"resources",QJsonArray{style(10,"<EXT0A color=blue font-size=36pt />"),
            QJsonObject{{"type",3},{"key",99},{"format",1},{"text",""},
                {"data","R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"}}}}};
    auto message=QJsonObject{{"version",1},{"action","display"},{"token","resources"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},{"compositionGeneration",1},{"ordinal",1},{"dictionaryId","electronic:0"}}},
        {"format","atok"},{"kind","dictionary"},{"heading","synthetic"},{"dictionaries",QJsonArray{entry}}};
    assert(viewer.message(message));app.processEvents();
    auto *browser=viewer.findChild<QTextBrowser*>();assert(browser);
    auto styled=browser->document()->find("large blue text");assert(!styled.isNull());
    assert(styled.charFormat().foreground().color()==QColor(Qt::blue));
    assert(styled.charFormat().fontPointSize()==36);
    auto plain=browser->document()->find("plain");assert(!plain.isNull());
    assert(plain.charFormat().fontPointSize()!=36);
    int images=0;QString firstImage;
    for(auto block=browser->document()->begin();block.isValid();block=block.next())
        for(auto it=block.begin();!it.atEnd();++it){auto f=it.fragment();if(f.isValid()&&f.charFormat().isImageFormat()){
            auto name=f.charFormat().toImageFormat().name();assert(name.startsWith("atok-image:"));firstImage=name;
            auto image=browser->document()->resource(QTextDocument::ImageResource,QUrl(name));
            assert(image.isValid()&&!image.isNull());++images;
        }}
    assert(images==1);
    assert(!browser->toPlainText().contains("unsupported:"));
    // copycontrol is present on actual embedded diagrams, not a reason to
    // suppress their visual rendering. Clipboard policy is tested separately.
    QApplication::clipboard()->setText("clipboard sentinel");
    auto diagramEntry=entry;diagramEntry["body"]="before<IMG source=99 copycontrol=\"true\" />after";
    auto diagramMessage=message;diagramMessage["dictionaries"]=QJsonArray{diagramEntry};
    Viewer diagram;assert(diagram.message(diagramMessage));
    auto *diagramBrowser=diagram.findChild<QTextBrowser*>();assert(diagramBrowser);
    assert(!diagramBrowser->toPlainText().contains("unsupported:"));
    assert(diagramBrowser->toHtml().contains("atok-image:"));
    assert(QApplication::clipboard()->text()=="clipboard sentinel");
    assert(diagramBrowser->textInteractionFlags().testFlag(Qt::TextSelectableByMouse));
    diagramBrowser->selectAll();diagramBrowser->copy();
    const auto *copied=QApplication::clipboard()->mimeData();assert(copied);
    assert(!copied->hasImage()&&!copied->html().contains("atok-image:"));
    assert(copied->text().contains("before")&&copied->text().contains("after"));
    // Only exact fold="false" is inline. Other/native-default values put
    // the image on its own line. Authoring 'type' never overrides wire format.
    for(const auto &fold:{QString("false"),QString("true"),QString("TRUE"),QString()}) {
        auto folded=entry;
        folded["body"]="before<IMG source=99 type=\"JPEG\" copycontrol=\"true\""+
            (fold.isEmpty()?QString():" fold=\""+fold+"\"")+" />after";
        auto foldMessage=message;foldMessage["dictionaries"]=QJsonArray{folded};
        Viewer foldViewer;assert(foldViewer.message(foldMessage));
        auto *foldBrowser=foldViewer.findChild<QTextBrowser*>();assert(foldBrowser);
        assert(!foldBrowser->toPlainText().contains("unsupported:"));
        auto before=foldBrowser->document()->find("before"),after=foldBrowser->document()->find("after");
        assert(!before.isNull()&&!after.isNull());
        QTextBlock imageBlock;int imageCount=0;
        for(auto block=foldBrowser->document()->begin();block.isValid();block=block.next())
            for(auto it=block.begin();!it.atEnd();++it){auto f=it.fragment();if(f.isValid()&&f.charFormat().isImageFormat()){
                imageBlock=block;++imageCount;
                assert(foldBrowser->document()->resource(QTextDocument::ImageResource,QUrl(f.charFormat().toImageFormat().name())).isValid());
            }}
        assert(imageCount==1);
        if(fold=="false")assert(before.block()==imageBlock&&after.block()==imageBlock);
        else assert(before.block().position()<imageBlock.position()&&imageBlock.position()<after.block().position());
        foldBrowser->selectAll();foldBrowser->copy();
        const auto *mime=QApplication::clipboard()->mimeData();assert(mime);
        assert(!mime->hasImage()&&!mime->html().contains("atok-image:"));
        assert(mime->text().contains("before")&&mime->text().contains("after"));
    }
    // Exact turn/color hints keep the supplied horizontal image visible. The
    // source image is rendered as-is; rotation and a separate vertical layout
    // are not implemented at this layer.
    for(const auto &body:{QString("before<IMG source=99 fold=\"false\" color=\"false\" turn=\"true\" copycontrol=\"true\" />after"),
                          QString("before<IMG source=99 color=\"false\" turn=\"true\" copycontrol=\"true\" />after")}) {
        auto hinted=entry;hinted["body"]=body;
        auto hintedMessage=message;hintedMessage["dictionaries"]=QJsonArray{hinted};
        Viewer hintedViewer;assert(hintedViewer.message(hintedMessage));
        auto *hintedBrowser=hintedViewer.findChild<QTextBrowser*>();assert(hintedBrowser);
        assert(!hintedBrowser->toPlainText().contains("unsupported:"));
        auto hintedBefore=hintedBrowser->document()->find("before");
        auto hintedAfter=hintedBrowser->document()->find("after");
        assert(!hintedBefore.isNull()&&!hintedAfter.isNull());
        QTextBlock hintedImageBlock;int hintedImages=0;
        for(auto block=hintedBrowser->document()->begin();block.isValid();block=block.next())
            for(auto it=block.begin();!it.atEnd();++it){auto f=it.fragment();
                if(f.isValid()&&f.charFormat().isImageFormat()){
                    hintedImageBlock=block;++hintedImages;
                    assert(hintedBrowser->document()->resource(QTextDocument::ImageResource,
                        QUrl(f.charFormat().toImageFormat().name())).isValid());
                }
            }
        assert(hintedImages==1);
        if(body.contains("fold=\"false\""))
            assert(hintedBefore.block()==hintedImageBlock&&hintedAfter.block()==hintedImageBlock);
        else
            assert(hintedBefore.block().position()<hintedImageBlock.position()&&
                   hintedImageBlock.position()<hintedAfter.block().position());
        QApplication::clipboard()->setText("hint clipboard sentinel");
        hintedBrowser->selectAll();hintedBrowser->copy();
        const auto *hintedMime=QApplication::clipboard()->mimeData();assert(hintedMime);
        assert(!hintedMime->hasImage()&&!hintedMime->html().contains("atok-image:"));
        assert(hintedMime->text().contains("before")&&hintedMime->text().contains("after"));
    }
    // No resource lookup may escape the delivered dictionary resource set.
    assert(!browser->document()->resource(QTextDocument::ImageResource,QUrl("file:///etc/passwd")).isValid());
    assert(!browser->document()->resource(QTextDocument::ImageResource,QUrl("https://example.invalid/image")).isValid());
    auto other=entry;other["id"]="electronic:1";other["name"]="Another arbitrary dictionary";
    other["body"]="<EXT0A>large blue text</EXT0A>";
    other["resources"]=QJsonArray{style(10,"<EXT0A color=red font-size=11pt />")};
    auto switched=message;switched["dictionaries"]=QJsonArray{entry,other};
    auto identity=message["identity"].toObject();identity["compositionGeneration"]=2;switched["identity"]=identity;
    assert(viewer.message(switched));auto *tabs=viewer.findChild<QTabBar*>();assert(tabs);tabs->setCurrentIndex(1);
    auto red=browser->document()->find("large blue text");assert(!red.isNull());
    assert(red.charFormat().foreground().color()==QColor(Qt::red)&&red.charFormat().fontPointSize()==11);
    assert(!browser->document()->resource(QTextDocument::ImageResource,QUrl(firstImage)).isValid());
    auto pixels=entry;pixels["body"]="<EXT0A>pixel-sized text</EXT0A>";
    pixels["resources"]=QJsonArray{style(10,"<EXT0A font-size=18px />")};
    auto pixelMessage=message;pixelMessage["dictionaries"]=QJsonArray{pixels};
    Viewer pixelViewer;assert(pixelViewer.message(pixelMessage));
    auto *pixelBrowser=pixelViewer.findChild<QTextBrowser*>();assert(pixelBrowser);
    auto pixelText=pixelBrowser->document()->find("pixel-sized text");assert(!pixelText.isNull());
    assert(pixelText.charFormat().font().pixelSize()==18);
    assert(!pixelBrowser->toPlainText().contains("unsupported:"));
    auto bad=entry;bad["resources"]=QJsonArray{QJsonObject{{"type",3},{"key",99},{"format",1},{"text",""},{"data","%%%not-base64%%%"}}};
    auto rejected=message;rejected["dictionaries"]=QJsonArray{bad};Viewer invalid;assert(!invalid.message(rejected));
    // Numeric identifiers are not capabilities for unrelated file/URL loading.
    auto missing=entry;missing["resources"]=QJsonArray{style(10,"<EXT0A color=blue font-size=36 />")};
    auto fallback=message;fallback["dictionaries"]=QJsonArray{missing};Viewer absent;
    assert(absent.message(fallback));auto *body=absent.findChild<QTextBrowser*>();assert(body);
    assert(body->toPlainText().contains("fallback"));
    assert(body->toPlainText().contains("unsupported:"));
    {
        // A detail tab shifted to global slot 1 by the explanation tab must
        // still resolve its image resource and KWIC copy replacement.
        Viewer shifted;
        auto shiftedEntry=entry;
        shiftedEntry["body"]="before <KWIC subst=\"copied selection\">kwic sample</KWIC> "
            "<IMG source=99 copycontrol=\"true\" /> after";
        auto shiftedMessage=message;
        shiftedMessage["scope"]="detail";
        auto shiftedIdentity=message["identity"].toObject();
        shiftedIdentity["contextGeneration"]=1;
        shiftedIdentity["targetKind"]="candidate";
        shiftedMessage["identity"]=shiftedIdentity;
        shiftedMessage["dictionaries"]=QJsonArray{shiftedEntry};
        assert(shifted.message(shiftedMessage));
        QJsonObject explainIdentity{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",1},{"ordinal",0},{"dictionaryId","explain"},{"targetKind","explain"}};
        QJsonObject explain{{"version",1},{"action","display"},{"scope","explain"},{"token","shifted-explain"},
            {"identity",explainIdentity},{"format","explain"},{"kind","校正解説"},{"heading","校正解説"},
            {"dictionaries",QJsonArray{QJsonObject{{"id","explain"},{"name","校正解説"},
                {"format","explain"},{"body","説明"},{"lines",QJsonArray{
                    QJsonObject{{"type",0},{"text","説明"},{"spans","00"}}}}}}}};
        assert(shifted.message(explain));
        auto *shiftedTabs=shifted.findChild<QTabBar*>();
        auto *shiftedBrowser=shifted.findChild<QTextBrowser*>();
        assert(shiftedTabs&&shiftedTabs->count()==2&&shiftedTabs->tabText(0)==QStringLiteral("校正解説"));
        shiftedTabs->setCurrentIndex(1);
        assert(shiftedBrowser);
        int shiftedImages=0;
        QString shiftedImageUrl;
        for(auto block=shiftedBrowser->document()->begin();block.isValid();block=block.next())
            for(auto it=block.begin();!it.atEnd();++it) {
                const auto fragment=it.fragment();
                if(!fragment.isValid()||!fragment.charFormat().isImageFormat()) continue;
                shiftedImageUrl=fragment.charFormat().toImageFormat().name();
                const auto image=shiftedBrowser->document()->resource(
                    QTextDocument::ImageResource,QUrl(shiftedImageUrl));
                assert(image.isValid()&&!image.isNull());
                ++shiftedImages;
            }
        assert(shiftedImages==1&&shiftedImageUrl.contains("-1-1"));
        auto kwic=shiftedBrowser->document()->find(QStringLiteral("kwic sample"));
        assert(!kwic.isNull());
        QApplication::clipboard()->setText("shifted copy sentinel");
        shiftedBrowser->setTextCursor(kwic);
        shiftedBrowser->copy();
        assert(QApplication::clipboard()->text()=="copied selection");
    }
    return 0;
}
