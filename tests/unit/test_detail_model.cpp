#include "detail_model.h"
#include <cassert>
#include <cstdint>
#include <stdexcept>
#include <string>

using namespace atok::detail;

int main()
{
    // Synthetic data only: product descriptions must remain outside Git.
    const std::vector<MarkupResource> definitions={
        {1,1,0,"<EXT01 font-weight=bold />",{}},{1,2,0,"",{}},
        {2,1,0,"<I1 text-indent=1 />",{}},{2,2,0,"<I2 text-indent=2 />",{}}};
    auto r = renderMarkup("<EXT01>見出し</EXT01>\n<I1>読み　よみ</I1>\n<KWIC>字</KWIC>",definitions);
    assert(r.html.find("見出し") != std::string::npos);
    assert(r.html.find("読み　よみ") != std::string::npos);
    assert(r.html.find("<EXT01>") == std::string::npos);
    assert(r.html.find("<I1>") == std::string::npos);
    assert(r.html.find("字") != std::string::npos);
    assert(r.html.find("<strong>字</strong>") == std::string::npos);
    assert(r.html.find("white-space: pre-wrap") != std::string::npos);
    auto links = renderMarkup("<URL href=\"https://example.invalid/map?q=x&amp;y=z\">地図</URL> <A href=\"架空線　\">路線</A>");
    assert(links.links.size() == 2);
    assert(links.links[0].kind == LinkKind::External);
    assert(links.links[0].target == "https://example.invalid/map?q=x&y=z");
    assert(links.links[1].kind == LinkKind::Dictionary);
    assert(links.links[1].target == "架空線　");
    // Links are opaque handles. The viewer must never load their original URL.
    assert(links.html.find("href=\"https:") == std::string::npos);
    assert(links.html.find("href=\"架空") == std::string::npos);
    auto hostile = renderMarkup("<script>alert(1)</script><img src=\"file:///etc/passwd\"><URL href=\"javascript:bad()\">bad</URL><A href=\"file:///secret\">internal</A>");
    assert(hostile.html.find("<script") == std::string::npos);
    assert(hostile.html.find("<img") == std::string::npos);
    assert(hostile.html.find("javascript:") == std::string::npos);
    assert(hostile.html.find("file:///") == std::string::npos);
    assert(hostile.html.find("alert(1)") != std::string::npos);
    assert(hostile.unsupported);
    auto unknown = renderMarkup("before<UNKNOWN>keep me</UNKNOWN>after");
    assert(unknown.unsupported);
    assert(unknown.html.find("keep me") != std::string::npos);
    // During markup implementation, unsupported presentation must stay visible
    // so missing formatting cannot silently pass acceptance.
    assert(unknown.html.find("[unsupported: UNKNOWN]") != std::string::npos);
    assert(unknown.html.find("[unsupported: /UNKNOWN]") != std::string::npos);
    auto future = renderMarkup("<CONTENTS><FUTURE appearance=\"not HTML\">before"
        "<KWIC>important</KWIC>after</FUTURE><KWIC>next</KWIC></CONTENTS>");
    assert(future.unsupported);
    assert(future.html.find("[unsupported: FUTURE]") != std::string::npos);
    assert(future.html.find("[unsupported: /FUTURE]") != std::string::npos);
    assert(future.html.find("important") != std::string::npos);
    assert(future.html.find("next") != std::string::npos);
    assert(future.html.find("<strong>") == std::string::npos);
    assert(future.html.find("appearance=") == std::string::npos);
    assert(future.html.find("before") < future.html.find("important"));
    assert(future.html.find("important") < future.html.find("after"));
    auto entities = renderMarkup("&lt;script&gt;&amp; \"quoted\"\n　spaces");
    assert(entities.html.find("<script>") == std::string::npos);
    assert(entities.html.find("&lt;script&gt;") != std::string::npos);
    bool oversized = false;
    try { (void)renderMarkup(std::string(262145, 'a')); }
    catch (const std::exception &) { oversized = true; }
    assert(oversized);
    bool invalidUtf8 = false;
    try { (void)renderMarkup(std::string("\xc0\xaf", 2)); }
    catch (const std::exception &) { invalidUtf8 = true; }
    assert(invalidUtf8);
    // Entry containers are structure, not visible unsupported-tag messages.
    auto contents=renderMarkup("<CONTENTS><EXT01>Synthetic first entry</EXT01>"
        "<URL href=\"https://example.invalid/map\">Map</URL></CONTENTS>"
        "<CONTENTS><EXT01>Synthetic second entry</EXT01>second body</CONTENTS>",definitions);
    assert(!contents.unsupported);
    assert(contents.html.find("unsupported: CONTENTS")==std::string::npos);
    assert(contents.html.find("unsupported: /CONTENTS")==std::string::npos);
    assert(contents.html.find("Synthetic first entry")<contents.html.find("Synthetic second entry"));
    assert(contents.links.size()==1&&contents.links[0].kind==LinkKind::External);
    assert(renderMarkup("<CONTENTS>unclosed").unsupported);
    auto records=renderMarkup("<CONTENTS>first line\n<I2><A href=\"合成線　\">Railway</A></I2>"
        "</CONTENTS><CONTENTS>second line</CONTENTS>",definitions);
    assert(!records.unsupported);
    assert(records.html.find("first line\n")!=std::string::npos);
    assert(records.html.find("</div><div",records.html.find("Railway"))!=std::string::npos);
    assert(records.links.size()==1&&records.links[0].kind==LinkKind::Dictionary);
    assert(records.links[0].target=="合成線　");
    assert(renderMarkup("<CONTENTS bogus=\"value\">text</CONTENTS>").unsupported);
    assert(renderMarkup("<CONTENTS><I1>text</CONTENTS></I1>").unsupported);
    // Variant references are dictionary anchors nested inside KWIC, not
    // actionable homonym IDs or arbitrary markup in plain-text sections.
    auto variant=renderMarkup("<EXT02><KWIC><A href=\"齋\">齋</A></KWIC></EXT02>",definitions);
    assert(!variant.unsupported&&variant.links.size()==1);
    assert(variant.links[0].kind==LinkKind::Dictionary&&variant.links[0].target=="齋");

    // This clock is injected: no sleep, event loop, or simulated End presses.
    Controller c;
    Identity a{1, 10, 20, 1, "dict-a"};
    c.observe(a, true, true, 0);
    assert(!c.due(999));
    auto first = c.due(1000);
    assert(first && first->identity == a);
    assert(!c.due(2000)); // one request per idle interval
    c.observe(a, true, true, 2100); // unchanged heartbeat does not invalidate
    assert(c.accept(*first));
    c.input(2200);
    assert(!c.accept(*first));
    c.observe(a, true, true, 2300);
    assert(!c.due(3299));
    auto next = c.due(3300);
    assert(next && next->token != first->token);
    Identity b = a;
    b.ordinal = 2; // even if candidate text is identical, identity differs
    c.observe(b, true, true, 3400);
    assert(!c.accept(*next));
    auto second = c.due(4400);
    assert(second && second->identity == b);
    c.observe(b, false, true, 4500); // focus loss
    assert(!c.accept(*second));
    assert(!c.due(9999));
    c.observe(b, true, false, 10000); // automatic display is disabled
    assert(!c.due(12000));
    auto manual = c.manual();
    assert(manual && c.accept(*manual));
    c.invalidate(); // commit, cancel, destruction, disconnect
    assert(!c.accept(*manual));
    assert(!c.manual());
    c.observe(a, true, true, 13000);
    c.input(13100); // while input transaction is in flight, never reserve work
    assert(!c.due(20000));
    c.observe(a, true, true, 20100);
    assert(!c.due(21099));
    assert(c.due(21100));
    return 0;
}
