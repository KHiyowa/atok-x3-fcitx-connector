#ifndef ATOK_DICSET_PROFILE_H
#define ATOK_DICSET_PROFILE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dicset_profile dicset_profile;

dicset_profile *dicset_profile_parse(const char *buf, size_t bytes);
void dicset_profile_free(dicset_profile *p);
int dicset_profile_edict_key(const char *key);
int dicset_profile_lookup(const dicset_profile *p, const char *section,
                          const char *key, const char **out);
/* Fixed read-only PropertyAux setting. Returns 1 only for the exact saved
 * value "英字"; missing, malformed, unsupported, or any other value is the
 * product-default numeric policy (0). */
int dicset_profile_candidate_key_alphabet(const dicset_profile *p);
int dicset_profile_userdic_value(const dicset_profile *p, const char *section,
                                 const char *actual, const char **out);
int dicset_profile_bitmask_value(const dicset_profile *p, const char *section,
                                 const char *key, const char **out);
int dicset_profile_prediction_frequency(const dicset_profile *p,
                                        const char *section, const char *key,
                                        const char **out);
/* Stored "[入力・変換] 次候補表示までの変換回数" as canonical ASCII decimal
 * 0..65535. 0 is a valid threshold. Returns 0 with *out set only for the
 * exact section/key; 1 when the key is absent or foreign (the LE value must be
 * kept); -1 for malformed values or arguments, with *out left untouched. */
int dicset_profile_candidate_count(const dicset_profile *p, const char *section,
                                   const char *key, const char **out);
int dicset_profile_kigo_value(const dicset_profile *p, const char *section,
                              const char *key, const char **out, int *quoted);
/* Returns saved dictionary display fields verbatim after profile grammar
 * validation; the asset name is opaque read-only data, never an open target. */
int dicset_profile_edict_value(const dicset_profile *p, const char *key,
                               const char **flag, const char **basename);
/* 省入力データ system slots １..３０ only. Read compatibility for both
 * ON|OFF,1,<basename>,<label> (four fields) and ON|OFF,1,<basename>
 * (three fields, stored label omitted, read as an empty label); a
 * three-field rejection was observed on the live machine on 2026-10-26.
 * The store serialization path remains unchanged; Get keeps a saved display label
 * only after the same bounded validation, while a three-field or empty-label
 * value stays canonical ON|OFF,1,<basename>, (trailing comma). The label is
 * at most DICSET_ABBREV_LABEL_MAX UTF-8 bytes, below the label-side 0x181
 * (385-byte) receive/up-down buffers and the 412-byte list buffer of the
 * genuine PropertyAux; 0x104 is the basename work buffer, not the label
 * limit. The combined basename+label text is capped at
 * DICSET_ABBREV_SAVE_TEXT_MAX (505) UTF-8 bytes for the 512-byte Save
 * intermediate buffer when a non-empty saved label is being exposed.
 * Three-field values and empty-label values retain their previous wire shape,
 * but not an exemption from the path-safety bound. Under the measured
 * 28-byte systemdic prefix, every canonical basename is capped at
 * DICSET_ABBREV_BASENAME_MAX UTF-8 bytes so it fits the LE's fixed 260-byte
 * path buffer; a longer/custom prefix reduces the safe maximum. Longer values fail closed in Get, Save, and
 * before any LE create. Longer non-empty-label combinations are fail-closed.
 * Connector code treats basename and label as opaque data and never opens or
 * stats the basename; the LE uses it to form the systemdic path. */
#define DICSET_ABBREV_LABEL_MAX 255u
#define DICSET_ABBREV_SAVE_TEXT_MAX 505u
#define DICSET_ABBREV_BASENAME_MAX 231u
enum dicset_abbrev_failure {
    DICSET_ABBREV_OK,
    DICSET_ABBREV_FIELDCOUNT,
    DICSET_ABBREV_FLAG,
    DICSET_ABBREV_TYPE,
    DICSET_ABBREV_BASENAME_EMPTY,
    DICSET_ABBREV_CONTROL,
    DICSET_ABBREV_LABEL_LENGTH,
    DICSET_ABBREV_COMBINED_LENGTH,
    DICSET_ABBREV_BASENAME_LENGTH,
    DICSET_ABBREV_ARGUMENT
};
struct dicset_abbrev_fields {
    const char *flag;
    size_t flag_length;
    const char *basename;
    size_t basename_length;
    const char *label;
    size_t label_length; /* 0 for a three-field value or a trailing comma */
    enum dicset_abbrev_failure failure;
    unsigned field_count; /* comma count + 1 for a non-empty saved value,
                            * saturated at 5 (meaning five or more) */
};
int dicset_profile_abbrev_key(const char *key);
int dicset_profile_abbrev_value(const dicset_profile *p, const char *section,
                                const char *key, struct dicset_abbrev_fields *out);
/* Returns 0 and writes the basename byte length for a canonical saved value,
 * 1 for a noncanonical value, and -1 for invalid arguments. */
int dicset_profile_abbrev_basename_length(const char *value, size_t *out);
/* Positive detection only: returns 1 when a canonical system slot contains a
 * basename longer than limit; malformed/unrelated bytes are ignored. */
int dicset_profile_scan_abbrev(const char *buf, size_t bytes, size_t limit);

#ifdef __cplusplus
}
#endif

#endif
