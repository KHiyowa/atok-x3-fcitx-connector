#ifndef ATOK_KANA_SAVE_POLICY_H
#define ATOK_KANA_SAVE_POLICY_H
#include "aux_wire.h"
#ifdef __cplusplus
extern "C" {
#endif
int kana_save_allowed(const uint32_t *, uint32_t, const aux_value *, uint32_t, int);
int kana_noop_save_allowed(const uint32_t *, uint32_t, const aux_value *, uint32_t, int);
int kana_finish_allowed(const uint32_t *, uint32_t, uint32_t, int, int);
int kana_mode_from_reply(const uint32_t *, uint32_t, const aux_value *, uint32_t, uint32_t, int *);
#ifdef __cplusplus
}
#endif
#endif
