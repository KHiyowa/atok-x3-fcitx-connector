#ifndef ATOK_LE_HOST_H
#define ATOK_LE_HOST_H
#include "atok_adapter.h"
#include <stdint.h>
#include <stddef.h>
#define HOST_SESSIONS 16
#define HOST_CORRECTION_MAX_DICTS 10
#ifndef HOST_SPAN_LINK_MAX_HOP_DEPTH
#define HOST_SPAN_LINK_MAX_HOP_DEPTH 4u
#endif
typedef enum {
    HOST_CORRECTION_ERROR=-1, HOST_CORRECTION_EXACT=0,
    HOST_CORRECTION_DETAIL_ONLY=1, HOST_CORRECTION_INPUT_UNPROVEN=2,
    HOST_CORRECTION_OUTPUT_SEEN=3
} host_correction_result;
typedef enum {
    HOST_SPAN_LINK_RESTORE_FAILED=-4,
    HOST_SPAN_LINK_SEARCH_FAILED=-3,
    HOST_SPAN_LINK_OUTPUT_SEEN=-2,
    HOST_SPAN_LINK_ERROR=-1,
    HOST_SPAN_LINK_EXACT=0,
    HOST_SPAN_LINK_NORMALIZED=1
} host_span_link_result;
typedef struct host_correction_capture {
    int active;
    /* 0: correction span (reverse + underline), 1: candidate-less type22
     * span (all reverse). The class is host-owned and copied with a lease. */
    int capture_class;
    uint64_t capture_output_sequence;
    uint32_t session_id;
    uint32_t span_link_sequence_high_water;
    int span_link_sequence_valid;
    uint64_t key_generation;
    int key_selected;
    unsigned metadata_revision, body_revision;
    int selected_at_capture;
    atok_text original_path, original_heading, original_body, original_prefix;
    struct {
        atok_text path, heading, body, prefix;
        unsigned metadata_revision, body_revision;
        uint64_t output_sequence;
        uint32_t depth;
        int valid;
    } link_hop;
    int allowed_count;
    atok_text allowed_paths[HOST_CORRECTION_MAX_DICTS];
    atok_text preedit;
    uint32_t *feedback;
    size_t feedback_count;
    int caret, focused;
    uint64_t display_hash;
    uint64_t link_page_generation;
    uint64_t link_page_nonce;
    uint64_t link_page_owner_nonce;
    uint64_t link_page_output_sequence;
    uint32_t link_page_index;
    int link_page_is_root;
    uint32_t link_slot_count;
    uint32_t link_source_index;
    int8_t link_slot_allowed[HOST_CORRECTION_MAX_DICTS];
} host_correction_capture;
typedef struct {
    /* Deliberate first stage: one owned root slot per host_session, no
     * READY/IN_USE page table and no non-root page records. */
    host_correction_capture snapshot;
    uint64_t generation;
    uint64_t nonce;
    uint64_t owner_nonce;
    unsigned metadata_revision, body_revision;
    unsigned verified_metadata_revision, verified_body_revision;
    uint64_t display_hash;
    uint64_t output_sequence;
    uint32_t origin_request;
    uint32_t source_index;
    uint32_t slot_count;
    uint32_t sequence_high_water;
    int sequence_valid;
    int lease_held;
    int8_t slot_allowed[HOST_CORRECTION_MAX_DICTS];
    int valid;
} host_span_link_root;
typedef struct {
    uint32_t session_id;
    uint32_t origin_request;
    uint64_t generation;
    uint64_t nonce;
    uint64_t owner_nonce;
    int valid;
} host_span_link_lease;
/* This is a caller self-attestation, not a capability: its fixed magic and
 * booleans are not bound to session/request/capture and can be reused. It
 * cannot prove that rc, render/audio, or send actually succeeded. Production
 * integration must validate those raw results at correction_span_reply's
 * single caller before constructing it. */
#define HOST_SPAN_LINK_PUBLISH_TOKEN_MAGIC UINT32_C(0x5132364c)
#define HOST_TYPE22_PUBLISH_TOKEN_MAGIC UINT32_C(0x5432324c)
enum { HOST_SPAN_LINK_Q26_STATUS_OK = 0, HOST_TYPE22_STATUS_OK = 0 };
typedef struct {
    uint32_t magic;
    int q26_status;
    int render_succeeded;
    int audio_succeeded;
    int reply_succeeded;
} host_span_link_publish_token;
typedef struct {
    /* Caller self-attestation, not a capability. Production caller must derive
     * each flag from the same q22 transaction's checked result. */
    uint32_t magic;
    int query_status;
    int render_succeeded;
    int audio_succeeded;
    int reply_succeeded;
} host_type22_publish_token;
typedef struct host_session {
    uint32_t id;
    uint64_t output_sequence;
    int output_sequence_overflow;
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
    host_span_link_root span_link_root;
    uint64_t span_link_generation;
    uint64_t span_link_last_nonce;
} host_session;
/* These APIs report and mutate only adapter-visible state; they cannot prove
 * LE-internal state or that no callback occurred between observations.
 * Host-only selection/restoration cannot guarantee COMMIT/FORWARD absence;
 * that requires the worker's outer output-observation scope.
 * Abort clears the capture but intentionally preserves any newer KEY grant:
 * this differs from the broader revoke wording in docs/ipc-v1.md. */
int host_correction_capture_begin(host_session *, host_correction_capture *);
/* Capture the post-type22 all-reverse state. This does not consume a KEY
 * grant; the caller must invoke it only after successful 110 construction and
 * before publishing the response. */
int host_type22_capture_begin(host_session *, host_correction_capture *);
int host_correction_select(host_session *, host_correction_capture *, uint32_t, const IMText *);
int host_correction_restore(host_session *, host_correction_capture *, uint32_t);
/* Re-run the fixed page-0 BasicAux prepare inside both current-span scopes;
 * succeeds only when the captured provider/input/body identity is preserved. */
int host_correction_republish(host_session *, host_correction_capture *, uint32_t,
                              uint32_t);
/* Hidden page-0 link lookup and one-shot restoration of the captured root.
 * ERROR includes invalid arguments and unproven input/display state; callers
 * must not continue the operation as if state were safe. After SEARCH_FAILED,
 * caller must attempt root restoration; if that cannot be proven, abort the
 * capture and quarantine the operation/session from further LE actions.
  * Search expected_path is an owned provider path (not the href
 * target). Search succeeds only after
 * finding word as an href in the current body and verifying the echoed
 * heading, new nonempty body, selected path, revisions, input and actions.
 * Its only LE frame is BasicAux index 1 SET
 * [5,1,0x8c000003,seq,2] plus the word. Search seq is nonzero, strictly greater
 * than every sequence already consumed by this capture, and <= INT_MAX-2:
 * the two remaining values are reserved for restore seq and its prepare.
 * Restore selects the captured path with
 * [5,1,0x8c000002,seq,target] plus path when needed, then sends fixed prepare
 * [6,0,0x81001001,seq+1,17,0] only if selection succeeded. Restore seq is
 * nonzero, greater than the capture high-water mark, and <= INT_MAX-1 so
 * seq+1 is representable as a positive signed int. Successful search leaves
 * capture active with a valid restore sequence available.
 * output_seen is the caller's sticky transaction flag; output observed during
 * either operation is also reported. A sticky output_seen argument returns
 * OUTPUT_SEEN without clearing capture; caller must abort. A session output
 * sequence overflow clears capture before returning OUTPUT_SEEN, so no retry
 * is possible. After SEARCH_FAILED, the call may have
 * changed LE display state: caller must restore root, then abort/quarantine if
 * restoration fails. OUTPUT_SEEN means do not send further LE actions; abort.
 * RESTORE_FAILED is terminal for this capture (it is cleared); do not retry.
 * These APIs inspect only adapter-visible state and do not prove LE internals.
 * They are host-only and intentionally have no production dispatch caller. */
host_span_link_result host_span_link_search(host_session *, host_correction_capture *,
                                              uint32_t, const IMText *word,
                                              const IMText *expected_path,
                                              int output_seen);
 /* Continue a hop chain only within the same transaction, through root
  * restoration. Revalidate a lease only after restoring the root. Overflow
  * and identity classification must match search(); reject depth at the cap,
  * reserve two sequence values, and leave unproven calls side-effect free. */
 host_span_link_result host_span_link_search_next(host_session *,
        host_correction_capture *,uint32_t,const IMText *,int);
host_span_link_result host_span_link_search_entry(host_session *,
                                                   host_correction_capture *,
                                                   uint32_t, const IMText *word,
                                                   uint32_t source_index,
                                                   int output_seen);
host_span_link_result host_span_link_restore_root(host_session *,
                                                    host_correction_capture *,
                                                    uint32_t, int output_seen);
host_span_link_result host_span_link_restore_root_ordered(host_session *,
                                                    host_correction_capture *,
                                                    uint32_t, int output_seen);
host_correction_result host_correction_verify(const host_session *, const host_correction_capture *, int);
void host_correction_clear(host_correction_capture *);
void host_correction_abort(host_session *, host_correction_capture *);
/* Publish only after q26 OK, render/audio success, and successful 114 send.
 * A future production caller must keep the q26 capture alive through send,
 * validate raw results at correction_span_reply, then publish. If publish
 * fails after 114 was sent, do not emit a later ERROR: preserve the already
 * delivered display and leave link unavailable. Call host_span_link_invalidate
 * on every accepted q26 failure, unproven/quarantine, and other terminal path
 * which does not publish. Any publish failure invalidates the prior root.
 * This API has no production caller yet. */
int host_span_link_publish_root(host_session *, const host_correction_capture *,
                                const host_span_link_publish_token *);
/* Invalidate the prior root when accepting q22, then capture only after its
 * selected-entry prepare. Publish a type22 root only after 110 was sent.
 * slot_paths binds each 110
 * displayed entry to one unique raw-enabled provider path; entries must form
 * the complete captured provider set. root_source_index is the selected entry
 * in the displayed 110 order. A lease exposes origin_request; a capture made
 * from that lease exposes the source-slot map for worker-side q27 checks. */
int host_span_link_publish_type22_root(host_session *,
        const host_correction_capture *, const host_type22_publish_token *,
        uint32_t origin_request, uint32_t root_source_index,
        const IMText *slot_paths, uint32_t slot_count);
/* Explicitly revoke this session's root, including q26 failure/quarantine. */
void host_span_link_invalidate(host_session *);
/* One-shot root provenance consumption. dst must be zero-initialized or
 * cleared; successful output is independently owned and caller-cleared. */
int host_span_link_capture_root(host_session *, host_correction_capture *);
/* A lease owns only session ID, generation, and publish-incarnation nonce; its
 * snapshot remains server-owned. Each root has one lease owner. Matching-root
 * integrity failures may invalidate that incarnation; aliases and stale
 * incarnations never clear an owner handle or damage a newer root. Output
 * observation/overflow or unfinished key grant forbids use. Only the
 * established empty-prefix normalization is accepted; nonempty prefixes
 * must match. Captures inherit a monotonic consumed-sequence high-water mark.
 * One-shot capture_root may coexist and consumes the root; its capture remains
 * usable only until a later incarnation is published. Destination must be
 * zero-initialized or host_correction_clear()'d. */
int host_span_link_lease_acquire(host_session *, host_span_link_lease *);
int host_span_link_lease_revalidate(host_session *, host_span_link_lease *);
/* Returns the type22 originating request ID bound to a live lease; generic
 * type26 roots have no such ID in this API. */
int host_span_link_lease_origin_request(host_session *, host_span_link_lease *,
                                        uint32_t *);
int host_span_link_lease_capture(host_session *, host_span_link_lease *,
                                host_correction_capture *);
/* clear() is local handle destruction only; it does not release server ownership.
 * Use release() to relinquish ownership, matching session/generation/nonce. */
void host_span_link_lease_clear(host_span_link_lease *);
int host_span_link_lease_release(host_session *, host_span_link_lease *);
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
