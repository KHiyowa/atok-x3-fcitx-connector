#include "detail_model.h"
#include <cassert>
#include <string>
using namespace atok::detail;
int main()
{
    auto link=renderMarkup("<URL href=\"https://example.invalid/\">map</URL><A href=\"reference\">ref</A>");
    assert(link.html.find("map</a>")!=std::string::npos);
    assert(link.html.find("ref</a>")!=std::string::npos);
    assert(!link.unsupported);
    auto entity=renderMarkup("&amp;lt;literal&amp;gt;");
    assert(entity.html.find("&amp;lt;literal&amp;gt;")!=std::string::npos); // decode once only
    auto broken=renderMarkup("<KWIC>x</I1>"); assert(broken.unsupported);
    auto unclosed=renderMarkup("<KWIC>x"); assert(unclosed.unsupported);
    auto control=renderMarkup("<URL href=\"https://example.invalid/\nsecret\">x</URL>");
    assert(control.links.empty() && control.unsupported);
    auto indent=renderMarkup("<EXT01>head</EXT01><EXT02>reading</EXT02><I1>one</I1><I2>two</I2>",{
        {1,1,0,"<EXT01 font-weight=bold />",{}},{1,2,0,"",{}},
        {2,1,0,"<I1 text-indent=1 />",{}},{2,2,0,"<I2 text-indent=2 />",{}}});
    // Formatting follows supplied definitions, never an EXT-number meaning.
    assert(indent.html.find("margin-left")!=std::string::npos);
    assert(indent.html.find("font-weight")!=std::string::npos || indent.html.find("<strong>")!=std::string::npos);
    Controller c;
    Identity id{1,1,1,1,"dict"};
    c.observe(id,true,true,0);
    c.observe(id,false,true,500);
    c.observe(id,true,true,5000);
    assert(!c.due(5000)); assert(!c.due(5999)); assert(c.due(6000));
    c.invalidate();
    c.observe(id,true,false,0);
    c.observe(id,true,true,5000);
    assert(!c.due(5000)); assert(c.due(6000));
    return 0;
}
