#include "detail_model.h"
#include <QApplication>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextTable>
#include <cassert>
int main(int argc,char **argv){
    QApplication app(argc,argv);
    auto rendered=atok::detail::renderMarkup(
        "<EXT01>outer red<TABLE id=7 border=1 bordercolor=red bgcolor=white><TR bgcolor=silver>"
        "<TD bgcolor=yellow>first cell</TD><TD><CONTENTS><EXT02>blue cell</EXT02></CONTENTS>"
        "<TABLE id=8 border=0><TR><TD>nested cell</TD></TR></TABLE></TD></TR></TABLE>"
        "<TABLE id=9 border=0 />outer restored</EXT01>",{
            {4,0,0,"<BASE color=black />",{}},{1,1,0,"<EXT01 color=red />",{}},{1,2,0,"<EXT02 color=blue />",{}}});
    assert(!rendered.unsupported);
    QTextDocument doc;doc.setHtml(QString::fromStdString(rendered.html));
    auto cursor=doc.find("first cell");assert(!cursor.isNull());
    auto *table=cursor.currentTable();assert(table&&table->rows()==1&&table->columns()==2);
    assert(cursor.charFormat().foreground().color()==QColor(Qt::black));
    assert(table->cellAt(0,0).format().background().color()==QColor(Qt::yellow));
    cursor=doc.find("blue cell");assert(!cursor.isNull());
    assert(cursor.charFormat().foreground().color()==QColor(Qt::blue));
    cursor=doc.find("nested cell");assert(!cursor.isNull()&&cursor.currentTable()&&cursor.currentTable()!=table);
    assert(cursor.charFormat().foreground().color()==QColor(Qt::black));
    cursor=doc.find("outer restored");assert(!cursor.isNull()&&cursor.charFormat().foreground().color()==QColor(Qt::red));
    auto bad=atok::detail::renderMarkup("<TABLE><TR><TD colspan=2>kept</TD></TR></TABLE>");
    assert(bad.unsupported&&bad.html.find("[unsupported:")!=std::string::npos);
    assert(bad.html.find("colspan=")==std::string::npos);
    return 0;
}
