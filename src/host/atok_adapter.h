#ifndef ATOK_ADAPTER_H
#define ATOK_ADAPTER_H

#include <stdint.h>
#include <stddef.h>
typedef uint32_t CARD32BIT;
#include "iml/SunIM.h"

/* Local prototype, not a wire protocol. All offsets/lengths are UTF16 units.
 * One object per input session; no global state and no ATOK internal calls.
 * Cached text is owned; emitted commit/key data is borrowed during callback.
 */
typedef struct { UTFCHAR *data; size_t length; } atok_text;
typedef enum { ATOK_COMMIT, ATOK_FORWARD_KEY } atok_output_kind;
typedef void (*atok_output_fn)(void *user, atok_output_kind kind, const void *data);
typedef struct {
    int focused, visible, total, ordinal, page_ordinal, page_count, page_start;
    uint64_t page_revision;
    atok_text candidates[9];
    atok_text comments[9];
    /* Per-candidate BasicAux HomonymID availability for the current page.
     * Opaque IDs are reduced to a boolean; 0 means no example entry. */
    int homonym_available[9];
    int homonym_visible, homonym_count;
    uint64_t homonym_revision;
    atok_text homonym_words[9], homonym_notes[9];
    atok_text preedit;
    /* Abbreviation prediction (byway) window type 0, bounded candidate set
     * (schema 2). prediction_visible is false until a 0x8a100001 Show(type=0)
     * arrives after the latest SetData; Hide(type=0), focus loss, preedit
     * change/done and commit revoke it. prediction_revision only increases and
     * never wraps to zero, so zero can mean "unseen" to consumers. A new
     * SetData replaces the whole previous set (no accumulation of successive
     * single-candidate pushes). prediction_count is 0..8 and every candidate
     * is owned and UTF-16 bounded to 32768 units; when prediction_count is 0
     * all texts are empty. The optional labels (SetData s0/s1) are owned and
     * never treated as candidate text. prediction_labelN_present distinguishes
     * an absent slot (zeroed IMText, e.g. the proofreading-correction variant
     * has no s1) from a present but empty label; malformed/NUL/unpaired-
     * surrogate labels are rejected before this cache is updated.
     * prediction_cursor is the raw SetData i6 value (0..count) and
     * prediction_has_correct is the raw i7 bit. */
    int prediction_visible;
    uint64_t prediction_revision;
    int prediction_count;
    atok_text prediction_candidates[8];
    int prediction_cursor;
    uint32_t prediction_has_correct;
    int prediction_label0_present, prediction_label1_present;
    atok_text prediction_label0, prediction_label1;
    atok_text electronic_names[10], electronic_paths[10], electronic_heading, electronic_body;
    /* electronic_enabled is the effective, display-safe flag. The raw LE flag
     * is kept separately (including for structurally incomplete slots) so the
     * worker can decide whether a missing name may be recovered from a known
     * read-only header. It is never exposed as a displayable name. */
    int electronic_count, electronic_selected, electronic_enabled[10], electronic_raw_enabled[10];
    unsigned electronic_metadata_revision, electronic_body_revision;
    uint32_t *preedit_feedback; /* Owned decoration flags, one per UTF16 unit. */
    int caret;
    atok_output_fn output;
    void *user;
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
/* 1 handled, 0 unrelated opcode/message, -1 malformed/unsupported/allocation.
 * Operand must already be a valid in-process ABI object, NOT untrusted bytes.
 */
int atok_adapter_instruction(atok_adapter *, unsigned opcode, const void *operand);
/* Visible same-word homonym explanation, otherwise the page's comment. */
const atok_text *atok_adapter_comment(const atok_adapter *, int candidate_index);
/* Whether the current page slot has a homonym/detail ID. The LE ID is opaque,
 * so only zero/non-zero is meaningful. Out-of-page and negative indices are 0. */
int atok_adapter_has_homonym(const atok_adapter *, int candidate_index);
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
