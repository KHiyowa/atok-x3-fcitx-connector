#include "detail_model.h"
#include "span_link_anchor.h"

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

static std::vector<std::uint16_t> ascii16(const std::string &s)
{
    std::vector<std::uint16_t> out;
    for (unsigned char c : s) out.push_back(c);
    return out;
}

static bool helper(const std::string &body, const std::string &word)
{
    const auto b = ascii16(body);
    const auto w = ascii16(word);
    return span_link_anchor_contains(b.data(), b.size(), w.data(), w.size()) != 0;
}

static bool viewer(const std::string &body, const std::string &word)
{
    const auto rendered = atok::detail::renderMarkup(body);
    for (const auto &link : rendered.links)
        if (link.kind == atok::detail::LinkKind::Dictionary && link.target == word)
            return true;
    return false;
}

static bool hasDictionaryLink(const std::string &body, const std::string &word)
{
    const auto rendered=atok::detail::renderMarkup(body);
    for (const auto &link : rendered.links)
        if (link.kind==atok::detail::LinkKind::Dictionary && link.target==word)
            return true;
    return false;
}

int main()
{
    struct Case { const char *body; const char *word; };
    const Case cases[] = {
        {"<a  href=\"word\">x</a>", "word"},
        {"<span x=\"><a href=\"word\">x</a>", "word"},
        {"<a href=\"x> <a href=\"word\">", "word"},
        {"<!-- \" --> <a href=\"word\">", "word"},
        {"<!-- ' --> <a href=\"word\">", "word"},
        {"<a\thref=\"word\">x</a>", "word"},
        {"<a\nhref=\"word\">x</a>", "word"},
        {"<span x=\"<\"><a href=\"word\">x</a>", "word"},
        {"<A href=\"word\">x</A>", "word"},
        {"<a/href=\"word\">x</a>", "word"},
        {"<A/href=\"word\">x</A>", "word"},
        {"<a/href='word'>x</a>", "word"},
        {"<!-- > <a href=\"word\"> -->", "word"},
        {"<a href=\"a&amp;b\">x</a>", "a&b"},
        {"<a href=\"a&amp;amp;b\">x</a>", "a&amp;b"},
        {"<url href=\"word\">x</url>", "word"},
        {"<a href=\"word\" title=\"x\">x</a>", "word"},
        {"<a href=\"a>b\">x</a>", "a>b"},
        {"<a href=\"a*b\">x</a>", "a*b"},
        {"<a href=\"a?b\">x</a>", "a?b"},
        {"<a href=\"a&quot;b\">x</a>", "a\"b"},
        {"<a href=\"a&lt;b\">x</a>", "a<b"},
        {"<a href=\"a&gt;b\">x</a>", "a>b"},
        {"<a href=\"a|b\">x</a>", "a|b"},
    };
    for (const auto &test : cases)
        assert(helper(test.body, test.word) == viewer(test.body, test.word));

    const Case wireForbidden[] = {
        {"<a href=\"a*b\">x</a>", "a*b"},
        {"<a href=\"a?b\">x</a>", "a?b"},
        {"<a href=\"a&quot;b\">x</a>", "a\"b"},
        {"<a href=\"a&lt;b\">x</a>", "a<b"},
        {"<a href=\"a&gt;b\">x</a>", "a>b"},
        {"<a href=\"a|b\">x</a>", "a|b"},
    };
    for (const auto &test : wireForbidden) {
        assert(!helper(test.body,test.word));
        assert(!hasDictionaryLink(test.body,test.word));
    }

    /* The link lookup rejects unsafe search text even if markup displays it. */
    assert(!helper("<a href=\"a:b\">x</a>", "a:b"));
    assert(!helper("<a href=\"a/b\">x</a>", "a/b"));
    assert(!helper("<a href=\"a\\b\">x</a>", "a\\b"));
    {
        const auto rendered=atok::detail::renderMarkup("<a href=\"分類:地名\">x</a>");
        const std::u16string word=u"分類:地名";
        const std::vector<std::uint16_t> units(word.begin(),word.end());
        std::vector<std::uint16_t> body={'<','a',' ','h','r','e','f','=','"'};
        body.insert(body.end(),units.begin(),units.end());
        body.push_back('"'); body.push_back('>');
        assert(rendered.links.size()==1 && rendered.links[0].target=="分類:地名");
        assert(span_link_anchor_contains(body.data(),body.size(),units.data(),units.size()));
    }
    return 0;
}
