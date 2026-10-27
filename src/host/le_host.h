#ifndef ATOK_LE_HOST_H
#define ATOK_LE_HOST_H
#include "atok_adapter.h"
#include <stdint.h>
#define HOST_SESSIONS 16
typedef struct host_session {
    uint32_t id;
    int triggered;
    uint64_t availability_signature;
    uint64_t availability_page_revision;
    int availability_valid[9];
    int availability_value[9];
    int hidden_detail_ensure_valid;
    uint32_t hidden_detail_ensure_ordinal;
    uint64_t hidden_detail_ensure_state_hash;
    uint64_t hidden_detail_ensure_page_revision;
    uint64_t hidden_detail_ensure_homonym_revision;
    int hidden_detail_homonym_fresh;
    uint64_t prediction_advertised_revision, prediction_state_hash;
    int prediction_advertised, prediction_consumed;
    iml_session_t le;
    atok_adapter ui;
} host_session;
/* Single-threaded prototype. Output callback's user is a host_session pointer. */
int host_open(const char *module, atok_output_fn output);
host_session *host_find(uint32_t id);
host_session *host_slot(int index);
int host_create(uint32_t id);
int host_destroy(uint32_t id);
int host_focus(uint32_t id, int focused);
int host_key(uint32_t id, int code, int character, int modifiers);
int host_lookup(uint32_t id, int action, int ordinal);
/* Narrow, fixed BasicAux lookup event (SET 0x81001001, evt=0x0e, arg=0) that
 * asks the LE to publish the selected candidate's example payload.  The AUX
 * index/event/string shape is not caller-controlled. */
int host_ensure_detail(uint32_t id, uint32_t ordinal);
/* Fixed BasicAux prediction selection (index 1); the caller supplies no AUX
 * identifiers or payload. event is the selected candidate index plus one
 * (1..count); the worker validates it against the advertised set. */
int host_prediction_select(uint32_t id, uint32_t event);
void host_current_span_scope(uint32_t id, int active);
/* Fixed BasicAux electronic-dictionary prepare/select operations used only by
 * the worker's validated dictionary query path. */
int host_basic_dictionary_prepare(uint32_t id, uint32_t ordinal, uint32_t sequence);
int host_basic_dictionary_select(uint32_t id, uint32_t ordinal, uint32_t sequence,
                                 int dictionary_index, IMText *path);
int host_basic_dictionary_availability(uint32_t id, uint32_t ordinal, uint32_t sequence,
                                      IMAuxDrawCallbackStruct **reply);
/* Fixed BasicAux internal-link traversal (0x8c000003, type 2) used only by the
 * worker's validated search path. The word is sent verbatim, never trimmed. */
int host_basic_dictionary_search(uint32_t id, uint32_t ordinal, uint32_t sequence,
                                 IMText *word);
/* reply is borrowed and valid only until host_aux_get_done(id). */
int host_aux_get(uint32_t id, int index, int integer_count, const int *integers,
                 int string_count, IMText *strings, IMAuxDrawCallbackStruct **reply);
void host_aux_get_done(uint32_t id);
int host_aux_set(uint32_t id, int index, int integer_count, const int *integers,
                 int string_count, IMText *strings);
void host_close(void);
void *host_file_function(const char *name);
int host_readonly_begin(uint32_t command);
int host_readonly_end(void);
#endif
