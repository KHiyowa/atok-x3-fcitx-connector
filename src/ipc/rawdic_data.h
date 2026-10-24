#ifndef ATOK_RAWDIC_DATA_H
#define ATOK_RAWDIC_DATA_H

#include "aux_wire.h"
#include <stddef.h>
#include <stdint.h>

#define RAWDIC_LIMIT (-2)

typedef struct {
    uint32_t type;
    uint32_t key;
} rawdic_key;

typedef struct {
    rawdic_key key;
    uint32_t format;
    uint16_t *text;
    size_t text_length;
    unsigned char *data;
    size_t data_length;
} rawdic_item;

typedef struct {
    rawdic_item *items;
    size_t count;
} rawdic_result;

int rawdic_decode_cmw(const aux_value *segments, size_t count, size_t limit,
                      unsigned char **out, size_t *length);
int rawdic_decode_reply(const uint32_t *ints, size_t ni,
                        const aux_value *values, size_t ns,
                        const uint16_t *path, size_t path_length,
                        const rawdic_key *expected, size_t count,
                        size_t max_bytes, rawdic_result *out);
void rawdic_result_free(rawdic_result *result);

#endif
