#ifndef ATOK_AUX_WIRE_H
#define ATOK_AUX_WIRE_H
#include <stddef.h>
#include <stdint.h>
#define AUX_WIRE_MAX_VALUES 4096u
#define AUX_WIRE_MAX_UNITS 32768u
typedef struct { uint32_t length; uint16_t *units; } aux_value;
int aux_wire_encode(uint32_t index, const uint32_t *integers, uint32_t integer_count,
                    const aux_value *strings, uint32_t string_count,
                    unsigned char **data, size_t *length);
int aux_wire_decode(const unsigned char *data, size_t length,
                    uint32_t *index, uint32_t *integer_count, aux_value **strings,
                    uint32_t *string_count);
void aux_wire_values_free(aux_value *strings, uint32_t count);
#endif
