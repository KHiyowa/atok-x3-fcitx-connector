#ifndef ATOK_WORKER_DICTIONARY_H
#define ATOK_WORKER_DICTIONARY_H

#include <stddef.h>
#include <stdint.h>

#include "../host/le_host.h"
#include "../ipc/aux_wire.h"
#include "../ipc/dicset_profile.h"
#include "../ipc/rawdic_data.h"

/* Hooks owned by the worker entry unit. The dictionary module never reaches
 * into main.c's static state or transport; every cross-unit operation is
 * explicit here. Dispatch, role/permission checks and readonly gating remain
 * in the caller. */
typedef struct worker_dictionary_ops {
    int (*ordinary_session)(uint32_t session);
    int (*hidden_detail_current)(const host_session *session, uint32_t ordinal);
    uint64_t (*detail_state_hash)(const atok_adapter *adapter);
    int (*ensure_detail)(host_session *session, uint32_t ordinal);
    /* Fixed host_ensure_detail call wrapped in the worker's ensure-output
     * suppression flags. Returns <0 on host failure or any observed output. */
    int (*ensure_page0)(uint32_t session, uint32_t ordinal);
    int (*valid_text)(const atok_text *text);
    int (*text_equal)(const atok_text *a, const atok_text *b);
    int (*copy_text)(const atok_text *source, atok_text *copy);
    int (*read_title)(atok_text *name, const atok_text *path);
    int (*decode_rawdic)(const uint32_t *integers, size_t integer_count,
                         const aux_value *values, size_t string_count,
                         const uint16_t *path, size_t path_length,
                         const rawdic_key *keys, size_t key_count,
                         size_t max_bytes, rawdic_result *decoded);
    int (*read_profile)(dicset_profile **out, int native);
    char *(*utf8_from_units)(const uint16_t *units, size_t length);
    uint32_t (*request_id)(void);
    int (*diag_enabled)(void);
    size_t (*put_text)(unsigned char *out, const UTFCHAR *data, size_t length);
    void (*send_message)(uint32_t type, uint32_t session, const void *data,
                         uint32_t length);
    int (*send_audio_chunks)(uint32_t session, const char *dictionary_id,
                              uint32_t key, uint32_t format,
                              const unsigned char *data, size_t length);
    /* Called only after a complete type22 reply has been sent and the
     * original selected dictionary has been restored. Paths are borrowed in
     * exact emitted/display order; IDs preserve the wire's electronic:N
     * numbering. The host callback refuses publication unless those IDs are
     * zero-based contiguous, so the displayed source position cannot alias a
     * different wire identity. */
    int (*publish_type22_root)(host_session *session,
                               const atok_text *slot_paths,
                               const uint32_t *wire_ids,
                               uint32_t slot_count,
                               uint32_t selected_slot);
} worker_dictionary_ops;

/* Read-only stage-1 transaction used by the opt-in schema-2 path.  The
 * caller owns the capture and must abort it after the transaction. */
#define WORKER_Q26_TX_FLAG_QUARANTINE_NOTICE 0x1u
enum worker_q26_tx_result {
    WORKER_Q26_TX_OK = 0,
    WORKER_Q26_TX_STALE = -1,
    WORKER_Q26_TX_UNPROVEN = -2,
    WORKER_Q26_TX_OUTPUT_SEEN = -3,
    WORKER_Q26_TX_SELECT_FAILED = -4,
    WORKER_Q26_TX_RESTORE_FAILED = -5,
    WORKER_Q26_TX_DETAIL_ONLY = -6,
    WORKER_Q26_TX_INTERNAL = -7
};
typedef struct worker_q26_tx_entry {
    /* Display-only identity; deliberately not an electronic:N link identity. */
    char public_id[32];
    atok_text owned_path;
    atok_text name;
    atok_text body;
    uint32_t resource_count;
    size_t resources_size;
    unsigned char *resources;
    uint32_t audio_count;
    struct worker_q26_tx_audio *audio;
} worker_q26_tx_entry;
typedef struct worker_q26_tx_audio {
    uint32_t key;
    uint32_t format;
    size_t length;
    unsigned char *data;
} worker_q26_tx_audio;
typedef struct worker_q26_tx_result_struct {
    uint32_t origin; /* 1 = schema-2 current-span display-only transaction */
    atok_text title;
    uint32_t selected_index; /* response-local entry index */
    uint32_t entry_count;
    worker_q26_tx_entry entries[HOST_CORRECTION_MAX_DICTS];
    uint32_t reserved_omissions;
} worker_q26_tx_result;

int worker_dictionary_correction_transaction(host_session *session,
    host_correction_capture *capture, uint32_t request_flags,
    const worker_dictionary_ops *ops, worker_q26_tx_result *result);
int worker_dictionary_correction_transaction_collect(host_session *session,
    host_correction_capture *capture, uint32_t request_flags,
    const worker_dictionary_ops *ops, worker_q26_tx_result *result);
int worker_dictionary_correction_send_audio(const host_session *session,
    const worker_q26_tx_result *result, const worker_dictionary_ops *ops);
void worker_dictionary_correction_result_free(worker_q26_tx_result *result);
int worker_dictionary_correction_render(const worker_q26_tx_result *result,
    unsigned char *payload, size_t cap, size_t *out);
int worker_dictionary_correction_render_schema2(
    const worker_q26_tx_result *result, unsigned char *payload,
    size_t cap, size_t *out);

/* Dictionary response construction. schema is validated strictly here; the
 * ordinary_session/state guards are re-applied before any LE interaction. */
int worker_dictionary_reply_version(host_session *session, uint32_t ordinal,
                                    uint32_t schema,
                                    const worker_dictionary_ops *ops);

/* Explicit internal-link traversal, sharing the same publication identity
 * table as the query path. */
int worker_dictionary_search_reply_version(host_session *session,
                                           uint32_t ordinal,
                                           const char *source_id,
                                           const atok_text *word,
                                           uint32_t schema,
                                           const worker_dictionary_ops *ops);
int worker_dictionary_span_link_resources(host_session *session,
    const atok_text *owned_path,const atok_text *body,const char *dictionary_id,
    unsigned char *out,size_t capacity,size_t *length,
    const worker_dictionary_ops *ops);
int worker_dictionary_span_link_resources_stage(host_session *session,
    const atok_text *owned_path,const atok_text *body,const char *dictionary_id,
    unsigned char *out,size_t capacity,size_t *length,
    worker_q26_tx_audio **audio,uint32_t *audio_count,
    const worker_dictionary_ops *ops);
void worker_dictionary_span_link_audio_free(worker_q26_tx_audio *audio,
                                             uint32_t count);
int worker_dictionary_span_link_send_audio(host_session *session,
    const char *dictionary_id,const worker_q26_tx_audio *audio,
    uint32_t count,const worker_dictionary_ops *ops);

/* Candidate-page availability query. Borrows the fixed BasicAux reply only
 * inside its readonly/output-suppressed transaction. */
int worker_dictionary_query_availability(host_session *session,
                                         uint32_t ordinal,
                                         const worker_dictionary_ops *ops);

/* Page-less current-span collection. */
int worker_dictionary_current_span_reply(host_session *session,
                                         const worker_dictionary_ops *ops);
int worker_dictionary_current_span_cache_reply(host_session *session,
                                               const worker_dictionary_ops *ops);

/* Stable public dictionary identities. State is private to this module. */
void worker_dictionary_identity_clear(int slot);
void worker_dictionary_identity_unpublish(int slot);
int worker_dictionary_identity_slot(const host_session *session);
int worker_dictionary_identity_index(int slot, const atok_text *path);
int worker_dictionary_parse_electronic_id(const char *id, int *index);

/* Output suppression shared with the worker's output callback. A COMMIT or
 * FORWARD seen while a dictionary query is active is recorded, dropped and
 * fails that query closed. */
int worker_dictionary_query_active(void);
int worker_dictionary_query_output_seen(void);
void worker_dictionary_note_output(void);
void worker_dictionary_query_scope_begin(void);
void worker_dictionary_query_scope_end(void);

/* Utility entry points kept independently testable. */
int worker_dictionary_collect_resource_keys(const atok_text *body,
                                            rawdic_key *keys,
                                            size_t *count);
void worker_dictionary_build_edict_order(const atok_text *paths, int count,
                                         int order[10],
                                         const worker_dictionary_ops *ops);

#endif
