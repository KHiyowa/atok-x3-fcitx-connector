// Exercise the actual viewer, not a separate mock QTextBrowser subclass.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <cassert>
#include <QComboBox>

static QJsonObject display(int generation, QString body=QStringLiteral("literal <b>not bold</b>"))
{
    return {{"version",1},{"action","display"},{"token",QString::number(generation)},
            {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
                {"compositionGeneration",generation},{"ordinal",1},{"dictionaryId","homonym"}}},
            {"format","plain"},{"kind","同音語用例"},{"heading","<b>literal heading</b>"},
            {"dictionaries",QJsonArray{QJsonObject{{"id","homonym"},{"name","用例"},{"body",body}}}}};
}
int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    Viewer viewer;
    assert(!viewer.isVisible());
    assert(viewer.windowTitle().contains(QStringLiteral("ATOK")));
    assert(viewer.minimumWidth()==180 && viewer.minimumHeight()==220);
    assert(viewer.testAttribute(Qt::WA_ShowWithoutActivating));
    viewer.message(display(1));
    auto *browser=viewer.findChild<QTextBrowser*>(); assert(browser);
    assert(viewer.isVisible());
    assert(browser->toPlainText()==QStringLiteral("literal <b>not bold</b>"));
    assert(!browser->openLinks() && !browser->openExternalLinks());
    for(auto *label:viewer.findChildren<QLabel*>()) assert(label->textFormat()==Qt::PlainText);
    bool literalHeadingSeen=false;
    for(auto *label:viewer.findChildren<QLabel*>()) {
        if(label->text()==QStringLiteral("<b>literal heading</b>")) {
            literalHeadingSeen=true;
            assert(label->font().bold());
        }
    }
    assert(literalHeadingSeen);
    assert(!viewer.findChild<QComboBox*>());
    auto *safe=static_cast<SafeBrowser*>(browser);
    assert(!safe->loadResource(QTextDocument::ImageResource,QUrl("file:///etc/passwd")).isValid());
    assert(!safe->loadResource(QTextDocument::ImageResource,QUrl("https://example.invalid/x")).isValid());
    auto hide=QJsonObject{{"version",1},{"action","hide"},{"identity",display(2)["identity"]}};
    auto hideIdentity=hide["identity"].toObject(); hideIdentity["ordinal"]=0; hide["identity"]=hideIdentity;
    viewer.message(hide); assert(!viewer.isVisible());
    viewer.message(display(1)); assert(!viewer.isVisible());
    viewer.message(display(2)); assert(!viewer.isVisible()); // hide is a tombstone, even at equal generation
    viewer.message(display(3)); assert(viewer.isVisible());
    assert(viewer.message(display(1,QStringLiteral("stale replacement"))));
    assert(viewer.isVisible());
    assert(browser->toPlainText()==QStringLiteral("literal <b>not bold</b>"));
    assert(viewer.message(hide)); assert(viewer.isVisible()); // an older hide must not dismiss the current detail
    auto invalid=display(4); invalid["format"]="html";
    viewer.message(invalid); assert(!viewer.isVisible()); // never leave stale data visible on invalid update
    viewer.message(display(5)); assert(viewer.isVisible());
    invalid=display(6); invalid["identity"]=QJsonObject{{"compositionGeneration",6}};
    viewer.message(invalid); assert(!viewer.isVisible());
    viewer.message(display(7)); assert(viewer.isVisible());
    invalid=display(8); invalid["identity"]=QJsonObject{{"session",-1},{"contextGeneration",1},
        {"compositionGeneration",8},{"ordinal",1},{"dictionaryId","homonym"}};
    viewer.message(invalid); assert(!viewer.isVisible());
    viewer.message(display(9)); assert(viewer.isVisible());
    auto rich=display(10,QStringLiteral("<KWIC>強調</KWIC>\n　保持")); rich["format"]="atok";
    viewer.message(rich);
    assert(browser->toPlainText().contains(QStringLiteral("強調")));
    assert(!browser->toPlainText().contains(QStringLiteral("<KWIC>")));
    viewer.message(display(11));
    invalid=display(12); invalid["dictionaries"]=QJsonArray{};
    viewer.message(invalid); assert(!viewer.isVisible());
    auto span=display(13,QStringLiteral("span-body"));span["format"]="atok";
    auto spanIdentity=span["identity"].toObject();
    spanIdentity["targetKind"]="span";spanIdentity["ordinal"]=0;
    spanIdentity["dictionaryId"]="electronic:0";span["identity"]=spanIdentity;
    span["dictionaries"]=QJsonArray{QJsonObject{{"id","electronic:0"},{"name","Dictionary"},{"body","span-body"}}};
    assert(viewer.message(span) && viewer.isVisible());
    assert(browser->toPlainText().contains(QStringLiteral("span-body")));
    auto badSpan=span;auto badIdentity=spanIdentity;
    badIdentity["compositionGeneration"]=14;badIdentity["ordinal"]=1;
    badSpan["identity"]=badIdentity;
    assert(!viewer.message(badSpan) && !viewer.isVisible());
    return 0;
}
