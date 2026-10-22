#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QClipboard>
#include <cassert>
int main(int argc,char **argv){
    QApplication app(argc,argv);Viewer viewer;
    auto entry=QJsonObject{{"id","electronic:0"},{"name","Synthetic KWIC"},{"format","atok"},
        {"body","X3COPYBOUNDARY_1-1-0-1_start_END "
        "<KWIC subst=\"first copy\">same text</KWIC> then "
        "<KWIC subst=\"second copy\">same text</KWIC> "
        "<KWIC subst=\"&lt;b&gt;literal&lt;/b&gt;\">last text</KWIC>"}};
    auto message=QJsonObject{{"version",1},{"action","display"},{"token","kwic"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},{"compositionGeneration",1},{"ordinal",1},{"dictionaryId","electronic:0"}}},
        {"format","atok"},{"kind","dictionary"},{"heading","synthetic"},{"dictionaries",QJsonArray{entry}}};
    QApplication::clipboard()->setText("sentinel");assert(viewer.message(message));
    auto *browser=viewer.findChild<QTextBrowser*>();assert(browser);
    assert(browser->toPlainText()=="X3COPYBOUNDARY_1-1-0-1_start_END same text then same text last text");
    assert(QApplication::clipboard()->text()=="sentinel");
    auto cursor=browser->document()->find("same text");assert(!cursor.isNull());
    assert(cursor.charFormat().fontWeight()<QFont::Bold);
    browser->setTextCursor(cursor);browser->copy();assert(QApplication::clipboard()->text()=="first copy");
    cursor=browser->document()->find("same text",cursor);assert(!cursor.isNull());
    browser->setTextCursor(cursor);browser->copy();assert(QApplication::clipboard()->text()=="second copy");
    cursor=browser->document()->find("last text");assert(!cursor.isNull());
    browser->setTextCursor(cursor);browser->copy();assert(QApplication::clipboard()->text()=="<b>literal</b>");
    assert(QApplication::clipboard()->mimeData()->html().contains("&lt;b&gt;literal&lt;/b&gt;"));
    return 0;
}
