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

#ifdef __cplusplus
}
#endif

#endif
