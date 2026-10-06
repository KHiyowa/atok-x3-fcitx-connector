#ifndef ATOK_PROPERTY_H
#define ATOK_PROPERTY_H
#include <stdint.h>
#define PROPERTY_TEXT_MAX 256
typedef struct { uint32_t length; uint16_t data[PROPERTY_TEXT_MAX]; } property_text;
/* Returns a copied value; no LE pointers survive this call. */
int host_property(uint32_t session, const property_text *section,
                  const property_text *key, const property_text *value,
                  property_text *result, int finish);
#endif
