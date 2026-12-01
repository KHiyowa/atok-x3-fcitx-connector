#ifndef ATOK_ADAPTER_H
#define ATOK_ADAPTER_H

#include <stdint.h>
#include <stddef.h>
#include "../ipc/detail_limits.h"
typedef uint32_t CARD32BIT;
#include "iml/SunIM.h"

/* Local prototype, not a wire protocol. All offsets/lengths are UTF16 units.
 * One object per input session; no global state and no ATOK internal calls.
 * Cached text is owned; emitted commit/key data is borrowed during callback.
 */
typedef struct { UTFCHAR *data; size_t length; } atok_text;
typedef struct {
    uint64_t sequence;
    uint32_t family, kind, origin;
    atok_text selected_dictionary_id;
} atok_window_action;
#define ATOK_WINDOW_ACTION_MAX 32
/* Connector safety bounds for the proofreading explanation cache. They are
 * local capacity limits, not product maxima. */
#define ATOK_EXPLAIN_MAX 16
#define ATOK_EXPLAIN_MAX_UNITS 4096
#define ATOK_EXPLAIN_TOTAL_UNITS 16384
typedef enum { ATOK_COMMIT, ATOK_FORWARD_KEY } atok_output_kind;
typedef void (*atok_output_fn)(void *user, atok_output_kind kind, const void *data);
typedef struct {
    int focused, visible, total, ordinal, page_ordinal, page_count, page_start;
    uint64_t page_revision;
    /* Reverse-decoration map and corresponding preedit text captured when a
     * candidate page is hidden, for detecting a changed converted region. */
    uint8_t *hidden_page_reverse;
    UTFCHAR *hidden_page_preedit;
    size_t hidden_page_reverse_length;
    int hidden_page_reverse_valid;
    atok_text candidates[9];
    atok_text comments[9];
    /* Per-candidate BasicAux HomonymID availability for the current page.
     * Opaque IDs are reduced to a boolean; 0 means no example entry. */
    int homonym_available[9];
    /* Each page slot's LE HomonymID kept as the opaque u32 that was sent.
     * The page column (ints[10+i]) and the group column (ints[5+T+i]) are the
     * same identity space, so a candidate pairs a group entry through it. */
    uint32_t candidate_homonym_ids[9];
    int homonym_visible, homonym_count;
    /* A structurally valid 0x88100003 group exceeded ATOK_HOMONYM_MAX and was
     * suppressed whole. The ordinal is the adapter ordinal current when the
     * notification arrived; a later valid group or ordinary cache clear
     * revokes the marker. */
    int homonym_suppressed, homonym_suppressed_ordinal;
    uint64_t homonym_revision;
    atok_text homonym_words[ATOK_HOMONYM_MAX], homonym_notes[ATOK_HOMONYM_MAX];
    /* Each cached group entry's opaque LE HomonymID, and the page_revision that
     * was current when the group arrived. A page notification starts a new
     * generation, and pairing is only trusted for the current one. */
    uint32_t homonym_ids[ATOK_HOMONYM_MAX];
    uint64_t homonym_page_revision;
    atok_text preedit;
    /* Abbreviation prediction (byway) window type 0, single candidate only.
     * prediction_visible is false until a 0x8a100001 Show(type=0) arrives after
     * the latest SetData; Hide(type=0), focus loss, preedit change/done and
     * commit revoke it. prediction_revision only increases and never wraps to
     * zero, so zero can mean "unseen" to consumers. prediction_text is owned;
     * labels (SetData s0/s1) are never treated as candidate text. */
    int prediction_visible;
    uint64_t prediction_revision;
    atok_text prediction_text;
    /* Indexed candidate cache is authoritative for display and selection.
     * prediction_text is retained as an independently owned compatibility
     * copy for single-candidate consumers. */
    atok_text prediction_candidates[8];
    int prediction_count, prediction_cursor;
    int prediction_kind; /* 1=ordinary suggestion, 2=proofreading correction */
    /* Proofreading explanation window (ExplainView 0x87100001..0x87100003).
     * explain_visible is false until a Show arrives after the latest SetData;
     * SetData alone never opens the window. explain_revision only increases
     * and never wraps to zero. explain_texts are owned UTF-16 bodies, and
     * explain_flags is an equally owned, same-length '0'/'1' span mask. The
     * cache lifetime is commit, preedit done, focus loss and session teardown;
     * a preedit edit is not a documented clear and is left untouched. */
    int explain_visible;
    uint64_t explain_revision;
    int explain_count;
    uint32_t explain_types[ATOK_EXPLAIN_MAX];
    atok_text explain_texts[ATOK_EXPLAIN_MAX];
    atok_text explain_flags[ATOK_EXPLAIN_MAX];
    atok_text electronic_names[10], electronic_paths[10], electronic_heading, electronic_body;
    atok_text electronic_lookup_prefix;
    /* electronic_enabled is the effective, display-safe flag. The raw LE flag
     * is kept separately (including for structurally incomplete slots) so the
     * worker can decide whether a missing name may be recovered from a known
     * read-only header. It is never exposed as a displayable name. */
    int electronic_count, electronic_selected, electronic_enabled[10], electronic_raw_enabled[10];
    unsigned electronic_metadata_revision, electronic_body_revision;
    uint64_t electronic_key_generation;
    uint64_t electronic_key_granted_generation;
    unsigned electronic_key_observed;
    unsigned electronic_key_metadata_revision, electronic_key_body_revision;
    int electronic_key_selected;
    int electronic_key_active, electronic_key_granted, electronic_key_invalidated;
    uint32_t *preedit_feedback; /* Owned decoration flags, one per UTF16 unit. */
    int caret;
    atok_output_fn output;
    void *user;
    atok_window_action window_actions[ATOK_WINDOW_ACTION_MAX];
    size_t window_action_count;
    unsigned window_action_origin;
    uint64_t window_action_sequence;
    int window_action_overflow;
} atok_adapter;
typedef struct {
    int values[6];
    IMAuxDrawCallbackStruct aux;
    IMInputEvent event;
} atok_request;

void atok_adapter_init(atok_adapter *, atok_output_fn, void *user);
void atok_adapter_destroy(atok_adapter *);
void atok_adapter_focus(atok_adapter *, int focused);
/* Revoke the byway prediction cache and increment its non-zero revision. */
void atok_adapter_clear_prediction(atok_adapter *);
/* Revoke the proofreading explanation cache and increment its non-zero
 * revision. Visibility is part of the cache: a later Show without a fresh
 * SetData never revives it. */
void atok_adapter_clear_explain(atok_adapter *);
/* 1 handled, 0 unrelated opcode/message, -1 malformed/unsupported/allocation.
 * Operand must already be a valid in-process ABI object, NOT untrusted bytes.
 */
int atok_adapter_instruction(atok_adapter *, unsigned opcode, const void *operand);
void atok_adapter_window_actions_begin(atok_adapter *, unsigned origin);
size_t atok_adapter_window_action_mark(const atok_adapter *);
int atok_adapter_window_actions_truncate(atok_adapter *, size_t mark);
void atok_adapter_key_transaction_begin(atok_adapter *);
void atok_adapter_key_transaction_finish(atok_adapter *, int succeeded);
int atok_adapter_current_span_cache_fresh(atok_adapter *, int consume);
size_t atok_adapter_window_action_count(const atok_adapter *);
const atok_window_action *atok_adapter_window_action_at(const atok_adapter *, size_t index);
/* Visible same-word homonym explanation, otherwise the page's comment. */
const atok_text *atok_adapter_comment(const atok_adapter *, int candidate_index);
/* Whether the current page slot has a homonym/detail ID. The LE ID is opaque,
 * so only zero/non-zero is meaningful. Out-of-page and negative indices are 0. */
int atok_adapter_has_homonym(const atok_adapter *, int candidate_index);
/* The opaque LE HomonymID of a page slot (ints[10+i]) and of a cached group
 * entry (ints[5+T+i]). Out-of-range indices read 0, which means "no identity". */
uint32_t atok_adapter_candidate_homonym_id(const atok_adapter *, int candidate_index);
uint32_t atok_adapter_homonym_id(const atok_adapter *, int entry_index);
/* Group entry index paired with a page slot by exact HomonymID identity, or -1
 * when the id is zero, absent, ambiguous, or the group is not from the current
 * page generation. It never inspects any text. */
int atok_adapter_homonym_pair(const atok_adapter *, int candidate_index);
int atok_adapter_electronic_count(const atok_adapter *);
const atok_text *atok_adapter_electronic_name(const atok_adapter *, int index);
const atok_text *atok_adapter_electronic_path(const atok_adapter *, int index);
int atok_adapter_electronic_raw_enabled(const atok_adapter *, int index);
const atok_text *atok_adapter_electronic_body(const atok_adapter *);
/* Requests live at a stable address until synchronous SendEvent returns.
 * Identity: GenericAux -> register BasicAux. Lookup: actions 1/2/4/5/6/7.
 */
void atok_adapter_identity(atok_request *);
int atok_adapter_lookup(const atok_adapter *, int action, int ordinal, atok_request *);

#endif
