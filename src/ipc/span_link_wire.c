#include "span_link_wire.h"
#include "wire.h"
#include <string.h>

static void put16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

static uint16_t get16(const unsigned char *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

int span_link_word_valid(const uint16_t *s, uint32_t n)
{
    uint32_t i;
    if (!s || n < 1 || n > 256) return 0;
    for (i = 0; i < n; ++i) {
        uint16_t c = s[i];
        if (!c || c < 0x20 || c == 0x7f || c == '/' || c == '\\' ||
            (c == ':' && !(i == 2 && n > 3 && s[0] == 0x5206 && s[1] == 0x985e)) ||
            c == '*' || c == '?' || c == '"' || c == '<' ||
            c == '>' || c == '|') return 0;
        if (c >= 0xd800 && c <= 0xdbff) {
            if (++i >= n || s[i] < 0xdc00 || s[i] > 0xdfff) return 0;
        } else if (c >= 0xdc00 && c <= 0xdfff) return 0;
    }
    return 1;
}

int span_link_query_encode(uint32_t origin, uint32_t source, const uint16_t *word, uint32_t n,
                           unsigned char *out, size_t cap, size_t *written)
{
    size_t need = 16u + (size_t)n * 2u;
    uint32_t i;
    if (written) *written = 0;
    if (!out || !written || !origin || source > 9 || !span_link_word_valid(word, n) ||
        need > cap || need > WIRE_MAX - 16u) return 0;
    wire_put(out, 1); /* schema */
    wire_put(out + 4, origin);
    wire_put(out + 8, source);
    wire_put(out + 12, n);
    for (i = 0; i < n; ++i) put16(out + 16 + i * 2, word[i]);
    *written = need;
    return 1;
}

int span_link_query_encode_chain(uint32_t origin, uint32_t source, const uint32_t *units,
                                const uint16_t *const *words, uint32_t count,
                                unsigned char *out, size_t cap, size_t *written)
{
    size_t need = 16;
    uint32_t i, j;
    if (written) *written = 0;
    if (!out || !written || !origin || source > 9 || !units || !words ||
        count < 2 || count > SPAN_LINK_MAX_CHAIN_WORDS) return 0;
    for (i = 0; i < count; ++i) {
        if (!span_link_word_valid(words[i], units[i])) return 0;
        need += 4u + (size_t)units[i] * 2u;
    }
    if (need > cap || need > WIRE_MAX - 16u) return 0;
    wire_put(out, 2);
    wire_put(out + 4, origin);
    wire_put(out + 8, source);
    wire_put(out + 12, count);
    j = 16;
    for (i = 0; i < count; ++i) {
        uint32_t k;
        wire_put(out + j, units[i]);
        j += 4;
        for (k = 0; k < units[i]; ++k, j += 2)
            put16(out + j, words[i][k]);
    }
    *written = need;
    return 1;
}

int span_link_query_decode(const unsigned char *data, size_t len,
                           span_link_query *q)
{
    uint32_t n, i, source, origin, schema;
    size_t pos;
    if (!data || !q || len < 16) return 0;
    schema = wire_u32(data);
    origin = wire_u32(data + 4);
    source = wire_u32(data + 8);
    n = wire_u32(data + 12);
    if (!origin || source > 9) return 0;
    if (schema == 1) {
        if (len < 18 || n < 1 || n > 256 ||
            len != 16u + (size_t)n * 2u) return 0;
        pos = 16;
        q->chain_count = 1;
        q->chain_units[0] = n;
        q->chain_utf16be[0] = data + pos;
    } else if (schema == 2) {
        if (len < 20 || n < 2 || n > SPAN_LINK_MAX_CHAIN_WORDS) return 0;
        pos = 16;
        for (i = 0; i < n; ++i) {
            uint32_t units;
            if (len - pos < 4) return 0;
            units = wire_u32(data + pos);
            pos += 4;
            if (units < 1 || units > 256 ||
                (size_t)units > (len - pos) / 2u) return 0;
            q->chain_units[i] = units;
            q->chain_utf16be[i] = data + pos;
            pos += (size_t)units * 2u;
        }
        if (pos != len) return 0;
        q->chain_count = n;
        n = q->chain_units[0];
    } else return 0;
    /* Validate every word directly, without alignment or allocation. */
    for (uint32_t chain = 0; chain < q->chain_count; ++chain) {
        uint32_t units = q->chain_units[chain], unit;
        const unsigned char *word = q->chain_utf16be[chain];
        for (unit = 0; unit < units; ++unit) {
            uint16_t c = get16(word + (size_t)unit * 2u);
            if (!c || c < 0x20 || c == 0x7f || c == '/' || c == '\\' ||
                (c == ':' && !(unit == 2 && units > 3 &&
                    get16(word) == 0x5206 && get16(word + 2) == 0x985e)) ||
                c == '*' || c == '?' || c == '"' || c == '<' ||
                c == '>' || c == '|') return 0;
            if (c >= 0xd800 && c <= 0xdbff) {
                uint16_t lo;
                if (++unit >= units) return 0;
                lo = get16(word + (size_t)unit * 2u);
                if (lo < 0xdc00 || lo > 0xdfff) return 0;
            } else if (c >= 0xdc00 && c <= 0xdfff) return 0;
        }
    }
    q->origin_request = origin;
    q->source_index = source;
    q->word_utf16be = q->chain_utf16be[0];
    q->word_units = q->chain_units[0];
    return 1;
}
