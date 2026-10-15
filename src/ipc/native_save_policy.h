#ifndef ATOK_NATIVE_SAVE_POLICY_H
#define ATOK_NATIVE_SAVE_POLICY_H
#include "aux_wire.h"
#ifdef __cplusplus
extern "C" {
#endif
int native_save_payload_allowed(uint32_t index, const uint32_t *integers,
                                uint32_t integer_count, const aux_value *texts,
                                uint32_t string_count);
#ifdef __cplusplus
}
#endif
#endif
