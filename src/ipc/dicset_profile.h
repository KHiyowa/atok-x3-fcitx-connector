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
int dicset_profile_userdic_value(const dicset_profile *p, const char *section,
                                 const char *actual, const char **out);
int dicset_profile_bitmask_value(const dicset_profile *p, const char *section,
                                 const char *key, const char **out);
/* Returns saved dictionary display fields verbatim after profile grammar
 * validation; the asset name is opaque read-only data, never an open target. */
int dicset_profile_edict_value(const dicset_profile *p, const char *key,
                               const char **flag, const char **basename);
/* 省入力データ system slots １..３０ only. The saved value is
 * ON|OFF,1,<basename>,<label>; the genuine Ar reader emits only
 * ON|OFF,1,<basename>, (no label), so expose the two wire fields separately.
 * The basename is opaque display data, never an open/stat target. */
enum dicset_abbrev_failure {
    DICSET_ABBREV_OK,
    DICSET_ABBREV_FIELDCOUNT,
    DICSET_ABBREV_FLAG,
    DICSET_ABBREV_TYPE,
    DICSET_ABBREV_BASENAME_EMPTY,
    DICSET_ABBREV_CONTROL,
    DICSET_ABBREV_ARGUMENT
};
struct dicset_abbrev_fields {
    const char *flag;
    size_t flag_length;
    const char *basename;
    size_t basename_length;
    enum dicset_abbrev_failure failure;
    unsigned field_count; /* comma count + 1 for a non-empty saved value,
                            * saturated at 5 (meaning five or more) */
};
int dicset_profile_abbrev_key(const char *key);
int dicset_profile_abbrev_value(const dicset_profile *p, const char *section,
                                const char *key, struct dicset_abbrev_fields *out);

#ifdef __cplusplus
}
#endif

#endif
