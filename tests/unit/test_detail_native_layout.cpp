#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QClipboard>
#include <QTextTable>
#include <QTextBlock>
#include <cassert>
static QJsonObject definition(int type,int key,const char *text){
    return {{"type",type},{"key",key},{"format",0},{"text",text},{"data",""}};
}
int main(int argc,char **argv){
    QApplication app(argc,argv);Viewer viewer;
    QJsonArray resources={definition(4,0,"<BASE color=black font-size=12pt font-weight=normal />"),
        definition(1,1,"<EXT01 color=red font-size=36pt font-weight=bold />"),definition(1,2,"<EXT02 color=blue />"),
        definition(1,3,"<EXT03 color=green font-size=11pt font-weight=normal />"),definition(2,1,"<I1 text-indent=7 />")};
    auto entry=QJsonObject{{"id","electronic:0"},{"name","Synthetic native layout"},{"format","atok"},
        {"body","<CONTENTS><EXT01>outer<EXT02>combined</EXT02>base-tail</EXT01> "
        "<KWIC subst=\"first copy\">same text</KWIC> then <KWIC subst=\"second copy\">same text</KWIC>"
        " <KWIC subst=\"&lt;b&gt;literal&lt;/b&gt;\">literal displayed</KWIC>"
        "<I1>line one\nline two</I1><HR size=2 color=blue />"
        "<TABLE id=7 border=1 bordercolor=red bgcolor=white><TR bgcolor=silver>"
        "<TD bgcolor=yellow><KWIC subst=\"cell copy\">cell one</KWIC></TD><TD><EXT02>blue cell</EXT02>"
        "<TABLE id=8 border=0><TR><TD>nested cell</TD></TR></TABLE></TD></TR></TABLE>"
        "<TABLE id=9 border=0 /></CONTENTS>"},{"resources",resources}};
    auto message=QJsonObject{{"version",1},{"action","display"},{"token","layout"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},{"compositionGeneration",1},{"ordinal",1},{"dictionaryId","electronic:0"}}},
        {"format","atok"},{"kind","dictionary"},{"heading","synthetic"},{"dictionaries",QJsonArray{entry}}};
    assert(viewer.message(message));auto *browser=viewer.findChild<QTextBrowser*>();assert(browser);
    auto *doc=browser->document();auto cursor=doc->find("outer");assert(!cursor.isNull());
    assert(cursor.charFormat().foreground().color()==QColor(Qt::red));
    assert(cursor.charFormat().fontPointSize()==36&&cursor.charFormat().fontWeight()>=QFont::Bold);
    cursor=doc->find("combined");assert(!cursor.isNull());
    assert(cursor.charFormat().foreground().color()==QColor(0,128,0)); // CSS green, not Qt lime.
    assert(cursor.charFormat().fontPointSize()==11&&cursor.charFormat().fontWeight()<QFont::Bold);
    cursor=doc->find("base-tail");assert(!cursor.isNull());
    assert(cursor.charFormat().foreground().color()==QColor(Qt::black));
    assert(cursor.charFormat().fontPointSize()==12&&cursor.charFormat().fontWeight()<QFont::Bold);
    cursor=doc->find("same text");assert(!cursor.isNull());
    assert(cursor.charFormat().fontWeight()<QFont::Bold);
    browser->setTextCursor(cursor);browser->copy();assert(QApplication::clipboard()->text()=="first copy");
    cursor=doc->find("same text",cursor);assert(!cursor.isNull());
    browser->setTextCursor(cursor);browser->copy();assert(QApplication::clipboard()->text()=="second copy");
    cursor=doc->find("literal displayed");assert(!cursor.isNull());browser->setTextCursor(cursor);browser->copy();
    assert(QApplication::clipboard()->text()=="<b>literal</b>");
    assert(QApplication::clipboard()->mimeData()->html().contains("&lt;b&gt;literal&lt;/b&gt;"));
    assert(!browser->toPlainText().contains("first copy"));
    assert(!browser->toPlainText().contains("unsupported:"));
    cursor=doc->find("cell one");assert(!cursor.isNull());
    auto *table=cursor.currentTable();assert(table&&table->rows()==1&&table->columns()==2);
    assert(table->cellAt(0,0).format().background().color()==QColor(Qt::yellow));
    browser->setTextCursor(cursor);browser->copy();assert(QApplication::clipboard()->text()=="cell copy");
    cursor=doc->find("blue cell");assert(cursor.charFormat().foreground().color()==QColor(Qt::blue));
    cursor=doc->find("nested cell");assert(!cursor.isNull()&&cursor.currentTable()&&cursor.currentTable()!=table);
    assert(browser->toHtml().contains("<hr"));
    cursor=doc->find("line one");assert(!cursor.isNull());
    assert(cursor.blockFormat().leftMargin()==56); // Native DLU: 7 * 8 pixels.
    return 0;
}
