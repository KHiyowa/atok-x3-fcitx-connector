#ifndef ATOK_KANA_BASELINE_H
#define ATOK_KANA_BASELINE_H
#include "aux_wire.h"
typedef struct kana_baseline kana_baseline;
typedef enum { KANA_SAVE_INVALID=1, KANA_SAVE_NO_BASELINE, KANA_SAVE_OTHER_CHANGED, KANA_SAVE_UNKNOWN_KEY, KANA_SAVE_INVALID_MODE, KANA_SAVE_ACCEPTED } kana_save_reason;
typedef struct { kana_save_reason reason; uint32_t changed_other, changed_mode; uint64_t key_fingerprint; } kana_save_diagnostic;
kana_baseline *kana_baseline_new(void);
void kana_baseline_free(kana_baseline *);
int kana_baseline_record(kana_baseline *,const uint32_t *,uint32_t,const aux_value *,uint32_t,uint32_t);
int kana_baseline_prepare_save(const kana_baseline *,const uint32_t *,uint32_t,const aux_value *,uint32_t,uint32_t [5],aux_value [3],uint32_t *);
int kana_baseline_prepare_save_diagnosed(const kana_baseline *,const uint32_t *,uint32_t,const aux_value *,uint32_t,uint32_t [5],aux_value [3],uint32_t *,kana_save_diagnostic *);
int kana_baseline_prepare_mode_only(const kana_baseline *,const uint32_t *,uint32_t,const aux_value *,uint32_t,uint32_t [5],aux_value [3],uint32_t *,kana_save_diagnostic *);
#endif
