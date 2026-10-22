#include "rawdic_data.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define RAWDIC_MAX_BYTES ((size_t)128u * 1024u * 1024u)

static int valid_utf16(const uint16_t *s, size_t n)
{
    if (n && !s) return 0;
    for (size_t i = 0; i < n; ++i) {
        if (!s[i]) return 0;
        if (s[i] >= 0xd800 && s[i] <= 0xdbff) {
            if (++i >= n || s[i] < 0xdc00 || s[i] > 0xdfff) return 0;
        } else if (s[i] >= 0xdc00 && s[i] <= 0xdfff) return 0;
    }
    return 1;
}

static int cmw_length(const aux_value *v, size_t *decoded)
{
    if (!v || v->length < 2 || v->length > AUX_WIRE_MAX_UNITS || !v->units)
        return -1;
    for (size_t i = 0; i < v->length; ++i)
        if (v->units[i] < 0x1000 || v->units[i] > 0x8fff) return -1;
    size_t n = ((size_t)(v->units[0] - 0x1000) << 15) +
               (size_t)(v->units[1] - 0x1000);
    if (n > (SIZE_MAX - 14) / 8) return -1;
    size_t payload_units = (n * 8 + 14) / 15;
    if (payload_units > SIZE_MAX - 2 || v->length != payload_units + 2)
        return -1;
    *decoded = n;
    return 0;
}

int rawdic_decode_cmw(const aux_value *segments, size_t count, size_t limit,
                      unsigned char **out, size_t *length)
{
    if (!out || !length) return -1;
    *out = NULL;
    *length = 0;
    if (!count || count > AUX_WIRE_MAX_VALUES || !segments ||
        limit > RAWDIC_MAX_BYTES) return -1;
    size_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t n;
        if (cmw_length(&segments[i], &n) < 0 || n > SIZE_MAX - total) return -1;
        total += n;
    }
    if (total > limit) return RAWDIC_LIMIT;
    unsigned char *result = total ? malloc(total) : NULL;
    if (total && !result) return -1;
    size_t pos = 0;
    for (size_t s = 0; s < count; ++s) {
        size_t n = ((size_t)(segments[s].units[0] - 0x1000) << 15) +
                   (size_t)(segments[s].units[1] - 0x1000);
        for (size_t b = 0; b < n; ++b) {
            unsigned byte = 0;
            for (unsigned k = 0; k < 8; ++k) {
                size_t bit = b * 8 + k;
                size_t ui = 2 + bit / 15;
                unsigned shift = 14u - (unsigned)(bit % 15);
                byte = (byte << 1) | ((segments[s].units[ui] - 0x1000) >> shift & 1u);
            }
            result[pos++] = (unsigned char)byte;
        }
    }
    *out = result;
    *length = total;
    return 0;
}

void rawdic_result_free(rawdic_result *result)
{
    if (!result) return;
    for (size_t i = 0; i < result->count; ++i) {
        free(result->items[i].text);
        free(result->items[i].data);
    }
    free(result->items);
    result->items = NULL;
    result->count = 0;
}

static int admitted(rawdic_key key)
{
    switch (key.type) {
    case 1: return key.key <= 255;
    case 2: return key.key >= 1 && key.key <= 3;
    case 3: return 1;
    case 4: return key.key == 0;
    default: return 0;
    }
}

int rawdic_decode_reply(const uint32_t *ints, size_t ni,
                        const aux_value *values, size_t ns,
                        const uint16_t *path, size_t path_length,
                        const rawdic_key *expected, size_t count,
                        size_t max_bytes, rawdic_result *out)
{
    if (!out) return -1;
    out->items = NULL;
    out->count = 0;
    if (!ints || !values || !path || !expected || !count ||
        count > AUX_WIRE_MAX_VALUES || ns > AUX_WIRE_MAX_VALUES || ns < 2 ||
        max_bytes > RAWDIC_MAX_BYTES) return -1;
    for (size_t i = 0; i < ns; ++i)
        if (values[i].length > AUX_WIRE_MAX_UNITS ||
            (values[i].length && !values[i].units)) return -1;
    if (ni != 5 + 4 * count ||
        ints[0] != ni || ints[1] != ns || ints[2] != UINT32_C(0x8c300011) ||
        ints[3] != 0 || ints[4] != count ||
        values[0].length != path_length ||
        (path_length && (!values[0].units || memcmp(values[0].units, path, path_length * sizeof(*path)))) ||
        !valid_utf16(path, path_length) || values[ns - 1].length != 0)
        return -1;
    size_t payloads = 0, text_bytes = 0, data_bytes = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t off = 5 + i * 4;
        rawdic_key key = {ints[off], ints[off + 1]};
        uint32_t format = ints[off + 2], segs = ints[off + 3];
        if (!admitted(key) || key.type != expected[i].type || key.key != expected[i].key ||
            segs > ns - 2 - payloads) return -1;
        payloads += segs;
        if (key.type == 1 || key.type == 2 || key.type == 4) {
            if (format != 0 || segs != 1) return -1;
            size_t n = values[1 + payloads - 1].length;
            if (!valid_utf16(values[1 + payloads - 1].units, n) || n > (SIZE_MAX - text_bytes) / sizeof(uint16_t)) return -1;
            text_bytes += n * sizeof(uint16_t);
        } else if (format == 0) {
            if (segs != 1 || values[payloads].length != 0) return -1;
        } else {
            if (!segs) return -1;
            for (size_t j = 0; j < segs; ++j) {
                size_t n;
                if (cmw_length(&values[payloads - segs + 1 + j], &n) < 0 ||
                    n > SIZE_MAX - data_bytes) return -1;
                data_bytes += n;
            }
        }
    }
    if (payloads + 2 != ns) return -1;
    if (text_bytes > RAWDIC_MAX_BYTES || data_bytes > RAWDIC_MAX_BYTES - text_bytes ||
        text_bytes + data_bytes > max_bytes) return RAWDIC_LIMIT;

    rawdic_result temp = {0};
    temp.items = calloc(count, sizeof(*temp.items));
    if (!temp.items) return -1;
    temp.count = count;
    size_t si = 1;
    for (size_t i = 0; i < count; ++i) {
        size_t off = 5 + i * 4;
        rawdic_item *item = &temp.items[i];
        item->key = (rawdic_key){ints[off], ints[off + 1]};
        item->format = ints[off + 2];
        size_t segs = ints[off + 3];
        if (item->key.type == 1 || item->key.type == 2 || item->key.type == 4) {
            item->text_length = values[si].length;
            size_t bytes = item->text_length * sizeof(uint16_t);
            if (bytes) {
                item->text = malloc(bytes);
                if (!item->text) goto fail;
                memcpy(item->text, values[si].units, bytes);
            }
            ++si;
        } else {
            if (segs == 1 && item->format == 0 && values[si].length == 0) { ++si; continue; }
            size_t bytes = 0;
            for (size_t j = 0; j < segs; ++j) {
                size_t n;
                if (cmw_length(&values[si + j], &n) < 0 || n > SIZE_MAX - bytes) goto fail;
                bytes += n;
            }
            if (rawdic_decode_cmw(values + si, segs, max_bytes, &item->data, &item->data_length) != 0) goto fail;
            si += segs;
        }
    }
    if (si != ns - 1) goto fail;
    *out = temp;
    return 0;
fail:
    rawdic_result_free(&temp);
    return -1;
}
