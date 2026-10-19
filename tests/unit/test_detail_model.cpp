#include "detail_model.h"
#include <cassert>
#include <cstdint>
#include <stdexcept>
#include <string>

using namespace atok::detail;

int main()
{
    // Synthetic data only: product descriptions must remain outside Git.
    auto r = renderMarkup("<EXT01>見出し</EXT01>\n<I1>読み　よみ</I1>\n<KWIC>字</KWIC>");
    assert(r.html.find("見出し") != std::string::npos);
    assert(r.html.find("読み　よみ") != std::string::npos);
    assert(r.html.find("<EXT01>") == std::string::npos);
    assert(r.html.find("<I1>") == std::string::npos);
    assert(r.html.find("<strong>字</strong>") != std::string::npos);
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
