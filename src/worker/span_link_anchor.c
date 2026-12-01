#include "span_link_anchor.h"

#include <string.h>

enum { MAX_WORD = 256, MAX_BODY = 262144 };

static int valid_utf16(const uint16_t *s, size_t n)
{
    size_t i;
    if (!s) return n == 0;
    for (i = 0; i < n; ++i) {
        if (s[i] >= 0xd800 && s[i] <= 0xdbff) {
            if (++i >= n || s[i] < 0xdc00 || s[i] > 0xdfff) return 0;
        } else if (s[i] >= 0xdc00 && s[i] <= 0xdfff) return 0;
    }
    return 1;
}

static int safe_word(const uint16_t *s, size_t n)
{
    size_t i;
    if (!s || !n || n > MAX_WORD || !valid_utf16(s, n)) return 0;
    for (i = 0; i < n; ++i)
        if (s[i] < 0x20 || s[i] == 0x7f ||
            (s[i] == ':' && !(i == 2 && n > 3 &&
                              s[0] == 0x5206 && s[1] == 0x985e)) ||
            s[i] == '/' || s[i] == '\\' || s[i] == '*' || s[i] == '?' ||
            s[i] == '"' || s[i] == '<' || s[i] == '>' || s[i] == '|')
            return 0;
    return 1;
}

static int ascii_at(const uint16_t *s, size_t n, size_t p, const char *v)
{
    size_t i, len = strlen(v);
    if (p + len > n) return 0;
    for (i = 0; i < len; ++i)
        if (s[p + i] != (unsigned char)v[i]) return 0;
    return 1;
}

static uint16_t ascii_lower(uint16_t c)
{
    return c >= 'A' && c <= 'Z' ? (uint16_t)(c + ('a' - 'A')) : c;
}

static int match_entity(const uint16_t *s, size_t n, size_t *p, uint16_t *c)
{
    static const struct { const char *entity; uint16_t value; } entities[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'},
        {"&quot;", '"'}, {"&apos;", '\''}, {"&#39;", '\''}
    };
    size_t i;
    for (i = 0; i < sizeof(entities) / sizeof(entities[0]); ++i) {
        size_t len = strlen(entities[i].entity);
        if (*p + len <= n && ascii_at(s, n, *p, entities[i].entity)) {
            *p += len;
            *c = entities[i].value;
            return 1;
        }
    }
    return 0;
}

/* Parse the exact safe subset accepted by detail_model.cpp for <a href=...>. */
static int link_target_matches(const uint16_t *tag, size_t n,
                               const uint16_t *word, size_t word_len)
{
    size_t p = 1, end, name_end, decoded = 0;
    uint16_t quote, c;
    if (n < 4 || tag[0] != '<' || tag[n - 1] != '>') return 0;
    name_end = p;
    while (name_end < n - 1 && tag[name_end] != ' ' &&
           tag[name_end] != '\t' && tag[name_end] != '\r' &&
           tag[name_end] != '\n') ++name_end;
    if (name_end != p + 1 || ascii_lower(tag[p]) != 'a') return 0;
    /* detail_model.cpp takes exactly the bytes after the first whitespace.
       Additional whitespace therefore prevents the literal href= prefix. */
    if (name_end >= n - 1) return 0;
    p = name_end + 1;
    if (!ascii_at(tag, n, p, "href=")) return 0;
    p += 5;
    if (p >= n || (tag[p] != '\'' && tag[p] != '"')) return 0;
    quote = tag[p++];
    end = p;
    while (end < n - 1 && tag[end] != quote) ++end;
    if (end == n - 1 || end + 1 != n - 1) return 0;
    while (p < end) {
        size_t before = p;
        if (!match_entity(tag, end, &p, &c)) c = tag[p++];
        if (decoded >= word_len || c != word[decoded++]) return 0;
        if (p == before) return 0;
    }
    return decoded == word_len;
}

int span_link_anchor_contains(const uint16_t *body, size_t body_len,
                              const uint16_t *word, size_t word_len)
{
    size_t p = 0;
    if (!body || !body_len || body_len > MAX_BODY || !safe_word(word, word_len) ||
        !valid_utf16(body, body_len)) return 0;
    while (p < body_len) {
        size_t start, end;
        if (body[p] != '<') { ++p; continue; }
        start = p++;
        {
            uint16_t quote = 0;
            while (p < body_len) {
                if (quote) {
                    if (body[p] == quote) quote = 0;
                } else if (body[p] == '"' || body[p] == '\'') {
                    quote = body[p];
                } else if (body[p] == '>') {
                    break;
                }
                ++p;
            }
            if (p == body_len) return 0;
        }
        end = ++p;
        /* Match viewer's tag.size()>4096 check (tag excludes angle brackets).
           An oversized unrelated tag is ignored, not allowed to hide later
           valid markup or cause an otherwise visible link to be lost. */
        if (end - start > 4098) continue;
        if (link_target_matches(body + start, end - start, word, word_len))
            return 1;
    }
    return 0;
}
