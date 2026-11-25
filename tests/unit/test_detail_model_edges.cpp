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
    // A dictionary headword is literal search text, not an external URL.
    // English phrases can contain ASCII spaces, including terminal spaces.
    for(const auto &target:{"synthetic phrase","synthetic phrase ","synthetic &amp; phrase"}) {
        auto phrase=renderMarkup(std::string("<A href=\"")+target+"\">reference</A>");
        assert(!phrase.unsupported&&phrase.links.size()==1);
        assert(phrase.links[0].kind==LinkKind::Dictionary);
        const std::string expected=std::string(target)=="synthetic &amp; phrase"?"synthetic & phrase":target;
        assert(phrase.links[0].target==expected);
    }
    for(const auto &target:{"bad\nword","bad\tword","file:///secret","https://example.invalid/"}) {
        auto rejected=renderMarkup(std::string("<A href=\"")+target+"\">reference</A>");
        assert(rejected.unsupported&&rejected.links.empty());
    }
    auto classification=renderMarkup("<A href=\"分類:地名\">地名</A>");
    assert(!classification.unsupported&&classification.links.size()==1);
    assert(classification.links[0].kind==LinkKind::Dictionary&&
           classification.links[0].target=="分類:地名");
    for(const auto &target:{"分類:","分類:地名:別","分類:a/b","分類:a\\b",
                            "http://example.invalid"}) {
        auto rejected=renderMarkup(std::string("<A href=\"")+target+"\">reference</A>");
        assert(rejected.unsupported&&rejected.links.empty());
    }
    for(const auto &markup:{"<A href=\"synthetic\" unknown=\"value\">reference</A>",
                            "<URL href=\"https://example.invalid/a b\">reference</URL>",
                            "<URL href=\"https://example.invalid/\" unknown=\"value\">reference</URL>"}) {
        auto rejected=renderMarkup(markup);
        assert(rejected.unsupported&&rejected.links.empty());
    }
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
