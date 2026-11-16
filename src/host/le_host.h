#ifndef ATOK_LE_HOST_H
#define ATOK_LE_HOST_H
#include "atok_adapter.h"
#include <stdint.h>
#include <stddef.h>
#define HOST_SESSIONS 16
#define HOST_CORRECTION_MAX_DICTS 10
typedef enum {
    HOST_CORRECTION_ERROR=-1, HOST_CORRECTION_EXACT=0,
    HOST_CORRECTION_DETAIL_ONLY=1, HOST_CORRECTION_INPUT_UNPROVEN=2,
    HOST_CORRECTION_OUTPUT_SEEN=3
} host_correction_result;
typedef struct host_correction_capture {
    int active;
    uint32_t session_id;
    uint64_t key_generation;
    int key_selected;
    unsigned metadata_revision, body_revision;
    int selected_at_capture;
    atok_text original_path, original_heading, original_body, original_prefix;
    int allowed_count;
    atok_text allowed_paths[HOST_CORRECTION_MAX_DICTS];
    atok_text preedit;
    uint32_t *feedback;
    size_t feedback_count;
    int caret, focused;
    uint64_t display_hash;
} host_correction_capture;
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
/* These APIs report and mutate only adapter-visible state; they cannot prove
 * LE-internal state or that no callback occurred between observations.
 * Host-only selection/restoration cannot guarantee COMMIT/FORWARD absence;
 * that requires the worker's outer output-observation scope.
 * Abort clears the capture but intentionally preserves any newer KEY grant:
 * this differs from the broader revoke wording in docs/ipc-v1.md. */
int host_correction_capture_begin(host_session *, host_correction_capture *);
int host_correction_select(host_session *, host_correction_capture *, uint32_t, const IMText *);
int host_correction_restore(host_session *, host_correction_capture *, uint32_t);
/* Re-run the fixed page-0 BasicAux prepare inside both current-span scopes;
 * succeeds only when the captured provider/input/body identity is preserved. */
int host_correction_republish(host_session *, host_correction_capture *, uint32_t,
                              uint32_t);
host_correction_result host_correction_verify(const host_session *, const host_correction_capture *, int);
void host_correction_clear(host_correction_capture *);
void host_correction_abort(host_session *, host_correction_capture *);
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
/* Fixed BasicAux prediction selection (index 1, event 1); caller supplies no
 * AUX identifiers or payload. */
int host_prediction_select(uint32_t id, uint32_t selection);
void host_current_span_scope(uint32_t id, int active);
void host_current_span_resource_scope(uint32_t id, const IMText *path, int active);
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
