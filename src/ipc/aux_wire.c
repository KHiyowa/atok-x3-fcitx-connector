#include "aux_wire.h"
#include "wire.h"
#include <stdlib.h>
#include <string.h>

static int valid_utf16(const uint16_t *s, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i) {
        if (s[i] == 0) return 0;
        if (s[i] >= 0xd800 && s[i] <= 0xdbff) {
            if (++i >= n || s[i] < 0xdc00 || s[i] > 0xdfff) return 0;
        } else if (s[i] >= 0xdc00 && s[i] <= 0xdfff) return 0;
    }
    return 1;
}

void aux_wire_values_free(aux_value *s, uint32_t count)
{
    if (!s) return;
    for (uint32_t i = 0; i < count; ++i) free(s[i].units);
    free(s);
}

int aux_wire_encode(uint32_t index, const uint32_t *ints, uint32_t ni, const aux_value *strings,
                    uint32_t ns, unsigned char **data, size_t *length)
{
    if (!data || !length || ni > AUX_WIRE_MAX_VALUES || ns > AUX_WIRE_MAX_VALUES ||
        (ni && !ints) || (ns && !strings)) return -1;
    if (index != 4 && index != 5) return -1;
    size_t total = 12;
    for (uint32_t i = 0; i < ns; ++i) {
        if (strings[i].length > AUX_WIRE_MAX_UNITS ||
            (strings[i].length && (!strings[i].units || !valid_utf16(strings[i].units, strings[i].length))) ||
            total > (size_t)WIRE_MAX - 16 - 4 - 2u * strings[i].length) return -1;
        total += 4 + 2u * strings[i].length;
    }
    if (ni > ((size_t)WIRE_MAX - 16 - total) / 4) return -1;
    total += 4u * ni;
    unsigned char *p = malloc(total);
    if (!p) return -1;
    wire_put(p, index); wire_put(p + 4, ni); wire_put(p + 8, ns);
    size_t off = 12;
    for (uint32_t i = 0; i < ni; ++i, off += 4) wire_put(p + off, ints[i]);
    for (uint32_t i = 0; i < ns; ++i) {
        wire_put(p + off, strings[i].length); off += 4;
        for (uint32_t j = 0; j < strings[i].length; ++j, off += 2) {
            p[off] = (unsigned char)(strings[i].units[j] >> 8);
            p[off + 1] = (unsigned char)strings[i].units[j];
        }
    }
    *data = p; *length = total; return 0;
}

int aux_wire_decode(const unsigned char *p, size_t length, uint32_t *index_out, uint32_t *ni_out,
                    aux_value **strings_out, uint32_t *ns_out)
{
    if (!p || !index_out || !ni_out || !strings_out || !ns_out || length < 12 || length > WIRE_MAX - 16) return -1;
    uint32_t index = wire_u32(p), ni = wire_u32(p + 4), ns = wire_u32(p + 8);
    if ((index != 4 && index != 5) || ni > AUX_WIRE_MAX_VALUES || ns > AUX_WIRE_MAX_VALUES || ni > (length - 12) / 4) return -1;
    size_t off = 12 + (size_t)ni * 4;
    aux_value *values = ns ? calloc(ns, sizeof(*values)) : NULL;
    if (ns && !values) return -1;
    for (uint32_t i = 0; i < ns; ++i) {
        if (length - off < 4) goto fail;
        uint32_t n = wire_u32(p + off); off += 4;
        if (n > AUX_WIRE_MAX_UNITS || n > (length - off) / 2) goto fail;
        values[i].length = n;
        if (n) {
            values[i].units = malloc((size_t)n * sizeof(uint16_t));
            if (!values[i].units) goto fail;
            for (uint32_t j = 0; j < n; ++j) values[i].units[j] = (uint16_t)((p[off + 2*j] << 8) | p[off + 2*j + 1]);
            if (!valid_utf16(values[i].units, n)) goto fail;
        }
        off += (size_t)n * 2;
    }
    if (off != length) goto fail;
    *index_out = index; *ni_out = ni; *ns_out = ns; *strings_out = values; return 0;
fail:
    aux_wire_values_free(values, ns); return -1;
}
