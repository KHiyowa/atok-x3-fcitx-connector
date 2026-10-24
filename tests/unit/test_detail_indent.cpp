#include "detail_model.h"
#include <QApplication>
#include <QTextDocument>
#include <QTextCursor>
#include <cassert>
int main(int argc,char **argv){
    QApplication app(argc,argv);
    auto result=atok::detail::renderMarkup("<I1>first\ncontinued</I1><I2>second</I2><I3>third</I3>",{
        {2,1,0,"<I1 text-indent=2 />",{}},{2,2,0,"<I2 text-indent=4 />",{}},{2,3,0,"<I3 text-indent=6 />",{}}});
    assert(!result.unsupported);QTextDocument doc;doc.setHtml(QString::fromStdString(result.html));
    for(const auto &item:std::vector<std::pair<const char*,double>>{{"first",16},{"continued",16},{"second",32},{"third",48}}){
        auto cursor=doc.find(item.first);assert(!cursor.isNull()&&cursor.blockFormat().leftMargin()==item.second);
    }
    auto defaults=atok::detail::renderMarkup("<I1>first</I1><I2>second</I2><I3>third</I3>",{
        {2,1,0,"",{}},{2,2,0,"",{}},{2,3,0,"",{}}});
    assert(!defaults.unsupported);doc.setHtml(QString::fromStdString(defaults.html));
    assert(doc.find("first").blockFormat().leftMargin()==32);
    assert(doc.find("second").blockFormat().leftMargin()==64);
    assert(doc.find("third").blockFormat().leftMargin()==96);
    auto nested=atok::detail::renderMarkup("<I1>single<I2>combined</I2>restored</I1>",{
        {2,1,0,"<I1 text-indent=2 />",{}},{2,2,0,"<I2 text-indent=4 />",{}}});
    assert(!nested.unsupported);doc.setHtml(QString::fromStdString(nested.html));
    assert(doc.find("single").blockFormat().leftMargin()==16);
    assert(doc.find("combined").blockFormat().leftMargin()==0);
    assert(doc.find("restored").blockFormat().leftMargin()==16);
    auto large=atok::detail::renderMarkup("<I1>large valid indent</I1>",{{2,1,0,"<I1 text-indent=257 />",{}}});
    assert(!large.unsupported);doc.setHtml(QString::fromStdString(large.html));
    assert(doc.find("large valid indent").blockFormat().leftMargin()==2056);
    return 0;
}
