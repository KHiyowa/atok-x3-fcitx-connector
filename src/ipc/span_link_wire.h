#ifndef ATOK_SPAN_LINK_WIRE_H
#define ATOK_SPAN_LINK_WIRE_H

#include <stddef.h>
#include <stdint.h>

#define SPAN_LINK_MAX_CHAIN_WORDS 4

/* Type 27 is deliberately separate from visible dictionary search (type 21).
 * source_index is only a 0..9 display position, never an authority/path. */
typedef struct {
    uint32_t origin_request;
    uint32_t source_index;
    const unsigned char *word_utf16be;
    uint32_t word_units;
    uint32_t chain_count;
    const unsigned char *chain_utf16be[SPAN_LINK_MAX_CHAIN_WORDS];
    uint32_t chain_units[SPAN_LINK_MAX_CHAIN_WORDS];
} span_link_query;

int span_link_query_encode(uint32_t origin_request, uint32_t source_index, const uint16_t *word,
                           uint32_t word_units, unsigned char *out,
                           size_t capacity, size_t *written);
int span_link_query_encode_chain(uint32_t origin_request, uint32_t source_index,
                                 const uint32_t *units, const uint16_t *const *words,
                                 uint32_t count, unsigned char *out, size_t capacity,
                                 size_t *written);
int span_link_query_decode(const unsigned char *data, size_t length,
                           span_link_query *query);
int span_link_word_valid(const uint16_t *word, uint32_t units);

#endif
