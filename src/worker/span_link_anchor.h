#ifndef ATOK_SPAN_LINK_ANCHOR_H
#define ATOK_SPAN_LINK_ANCHOR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* True only when word is a safe dictionary target in a displayed <a href>. */
int span_link_anchor_contains(const uint16_t *body, size_t body_len,
                              const uint16_t *word, size_t word_len);

#ifdef __cplusplus
}
#endif

#endif
