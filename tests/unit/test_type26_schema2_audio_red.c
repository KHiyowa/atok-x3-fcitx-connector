/* Executable probe for schema-2 CURRENT_SPAN
 * audio. Adapted from tests/unit/test_type26_schema2_tx_host.c at HEAD
 * 908c36b; it keeps the real worker dispatch, real le_host.c
 * capture/select/restore/verify/adapter and only replaces dictionary I/O,
 * profile reads and the transport sinks.
 *
 * The new modes pin the missing contract:
 *   - correction resources are fetched through the real correction resource
 *     scope (host_current_span_scope + host_current_span_resource_scope);
 *   - every audio chunk is sent through ops->send_audio_chunks BEFORE the 114
 *     that declares it, with the entry's own span-only:N identity;
 *   - the 114 declares images inline and audio as format-only, empty data;
 *   - if any audio send fails, NO 114 is emitted (all-or-nothing), so the FE
 *     never attaches a partial assembly;
 *   - two entries carrying the same audio key stay isolated by entry id.
 *
 * No product LE, no store, no GUI, no real home.
 *
 * Modes:
 *   h-order              first correction span, NO published identity: the
 *                        fallback settings-order path must produce the saved
 *                        [辞書引き] order, restore must be a pure no-op, and no
 *                        transport send may happen.
 *   h-select-bad-body    LE accepts the select but publishes an empty body:
 *                        real host rejects it -> SELECT_FAILED, restore runs,
 *                        no partial result.
 *   h-input-mutate       LE mutates the preedit during a select: UNPROVEN,
 *                        the later restore cannot run (host rejects it).
 *   h-input-safe-restore-refused  restore is refused with input bytes intact:
 *                        result is still rejected, never presented as success.
 *   h-output-raw         COMMIT callback observed inside the outer scope:
 *                        OUTPUT_SEEN, dropped, later providers not selected,
 *                        restore still runs.
 *   h-output-commit      COMMIT through the adapter's own IMM_COMMIT path (the
 *                        adapter also clears electronic state): what the
 *                        transaction reports and what happens to restore.
 *   dispatch-schema2-resources       images + audio under the real host scope.
 *   dispatch-schema2-audio-fail      first audio send fails: no 114.
 *   dispatch-schema2-audio-partial   entry 0 audio sent, entry 1 fails: no 114.
 *   dispatch-schema2-audio-same-key  both entries carry key 17, ids stay apart.
 *   dispatch-schema2-images-eight    multi-batch image fetch with BASE every time.
 *   dispatch-schema2-image-sound-real-image same-key actual image survives.
 *   dispatch-schema2-image-sound-real-image-limit-split same result after split.
 *   dispatch-schema2-base-missing    malformed BASE reply fails closed.
 *   dispatch-schema2-shared-budget   sound batches stop at the shared 64-call cap.
 *   dispatch-schema2-resource-input-drift  input drift emits no partial 114.
 *   dispatch-schema2-resource-output sticky output emits no partial 114.
 *   dispatch-schema2-entry-budgets  each entry gets its own fixed 96 KiB blob cap.
 *   renderer-*          malformed schema-2 resource blobs fail closed.
 *   render-over-8m      renderer rejects aggregate staging above 8 MiB.
 *   send-audio-*        staged chunks must match declarations and stay <=8 MiB.
 */
#define _GNU_SOURCE
#define host_correction_abort host_correction_abort_real
#include "le_host.c"
#undef host_correction_abort
#include "worker_dictionary.h"

static unsigned tracked_abort_calls;
static unsigned tracked_abort_active_calls;
static unsigned tracked_abort_owned_mask;
static int force_schema2_render_failure;
static void tracked_host_correction_abort(host_session *, host_correction_capture *);
static int tracked_schema2_render(const worker_q26_tx_result *,
                                  unsigned char *, size_t, size_t *);

#define main worker_process_entry
#define output worker_dispatch_output
#define host_correction_abort tracked_host_correction_abort
#define worker_dictionary_correction_render_schema2 tracked_schema2_render
#include "../../src/worker/main.c"
#undef worker_dictionary_correction_render_schema2
#undef host_correction_abort
#undef output
#undef main
#define dicset_profile_free dicset_profile_free_unused
#define dicset_profile_edict_value dicset_profile_edict_value_unused
#include "../../src/ipc/dicset_profile.c"
#undef dicset_profile_free
#undef dicset_profile_edict_value
#define rawdic_result_free rawdic_result_free_unused
#include "../../src/ipc/rawdic_data.c"
#undef rawdic_result_free
#include "native_store.h"

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Fixture-only seam: count the production caller's abort call and prove it
 * was given a still-owned capture before delegating to the real host abort.
 * This makes missing aborts observable in plain builds, not just via LSan. */
static void tracked_host_correction_abort(host_session *session,
                                          host_correction_capture *capture)
{
    ++tracked_abort_calls;
    if (capture && capture->active) {
        ++tracked_abort_active_calls;
        if (capture->original_path.data) tracked_abort_owned_mask |= 1u;
        if (capture->original_body.data) tracked_abort_owned_mask |= 2u;
        if (capture->original_prefix.data) tracked_abort_owned_mask |= 4u;
        if (capture->feedback) tracked_abort_owned_mask |= 8u;
    }
    host_correction_abort_real(session, capture);
}

/* Fault injection is local to this synthetic dispatch fixture.  Production
 * rendering remains untouched; the wrapper otherwise calls the real renderer. */
static int tracked_schema2_render(const worker_q26_tx_result *result,
                                  unsigned char *payload, size_t capacity,
                                  size_t *length)
{
    if (force_schema2_render_failure) return -1;
    return worker_dictionary_correction_render_schema2(result, payload,
                                                        capacity, length);
}

/* Backends that normally live in local_fop.c / native_store.c. */
iml_methods_t _iml_methods;
iml_methods_wrapper_t _iml_methods_wrapper;
int host_native_mode(void) { return 0; }
void *host_file_function(const char *name) { (void)name; return NULL; }
int host_native_store_dup(void) { return -1; }
int host_readonly_begin(uint32_t command) { (void)command; return 0; }
int host_readonly_end(void) { return 0; }

/* ipc unit stubs (ordering helper + resource bookkeeping only) */
void dicset_profile_free(dicset_profile *p) { (void)p; }
int dicset_profile_edict_value(const dicset_profile *p, const char *key,
                               const char **flag, const char **basename)
{
    (void)p;
    static const char *names[3] = {"D2.DRT", "D0.DRT", "D1.DRT"};
    static const char *prefixes[2] = {"日本語辞書", "英語辞書"};
    for (int lang = 0; lang < 2; lang++)
        for (int slot = 1; slot <= 30; slot++) {
            char want[64];
            size_t n = strlen(prefixes[lang]), k = n;
            memcpy(want, prefixes[lang], n);
            want[k++] = (char)0xef; want[k++] = (char)0xbc;
            want[k++] = (char)(0x90 + slot % 10);
            want[k] = 0;
            if (strcmp(want, key)) continue;
            if (lang == 0 && slot <= 3) { *flag = "ON"; *basename = names[slot - 1]; return 0; }
            *flag = "ON"; *basename = ""; return 0;
        }
    *flag = ""; *basename = ""; return 0;
}
void rawdic_result_free(rawdic_result *r)
{
    if (!r) return;
    for (size_t i = 0; i < r->count; i++) { free(r->items[i].text); free(r->items[i].data); }
    free(r->items); *r = (rawdic_result){0};
}

static host_session *S;
static unsigned event_calls, cleanup_calls, output_events;
static unsigned key_events;
static if_methods_t fake_methods;
static const UTFCHAR *expected_event_path;

#define PROVIDER_MAX 4
static atok_text prov_path[PROVIDER_MAX], prov_name[PROVIDER_MAX], prov_body[PROVIDER_MAX];
static int order[PROVIDER_MAX] = {0, 1, 2, 3};
static int provider_count;

static void *owned[64];
static unsigned owned_count;
static void *owned_alloc(size_t bytes)
{
    void *p = calloc(1, bytes ? bytes : 1);
    assert(p && owned_count < sizeof owned / sizeof owned[0]);
    owned[owned_count++] = p;
    return p;
}
static UTFCHAR *make_text(const char *ascii)
{
    size_t n = strlen(ascii);
    UTFCHAR *p = calloc(1, (n + 1) * sizeof(*p));
    assert(p);
    for (size_t i = 0; i < n; ++i) p[i] = (UTFCHAR)(unsigned char)ascii[i];
    return p;
}
static atok_text ascii_text(const char *ascii)
{
    atok_text t = {make_text(ascii), strlen(ascii)};
    return t;
}
static int text_matches(const atok_text *t, const char *ascii)
{
    if (!t || !t->data || t->length != strlen(ascii)) return 0;
    for (size_t i = 0; i < t->length; i++)
        if (t->data[i] != (UTFCHAR)(unsigned char)ascii[i]) return 0;
    return 1;
}

enum behavior { B_NORMAL, B_SELECT_BAD, B_INPUT_MUTATE, B_OUTPUT_RAW, B_OUTPUT_COMMIT, B_RESTORE_REFUSE, B_OUTPUT_INPUT_MUTATE, B_ROTATE_SLOT, B_ROTATE_PREFIX, B_RESOURCE_INPUT_MUTATE, B_RESOURCE_OUTPUT };
static enum behavior behavior;
static unsigned commit_at_event = 1;

/* Synthetic RAW resource replies.  resource_mode bit 0 serves images
 * (type 3, key < 16, format 1) and bit 1 serves audio (type 3, key >= 16,
 * format 17).  The LE reply uses the exact 0x8c300011 shape that the real
 * rawdic decoder consumes. */
#define RAWDIC_BATCH_KEYS 16u
#define RAWDIC_REQUEST_LIMIT 8u
static IMAuxDrawCallbackStruct raw_reply;
static int raw_ints[5 + 4 * RAWDIC_BATCH_KEYS];
static IMText raw_texts[RAWDIC_BATCH_KEYS + 4];
static UTFCHAR raw_cmw[RAWDIC_BATCH_KEYS][32768];
static int resource_mode;
static unsigned aux_calls, aux_max_keys, aux_without_base, aux_over_limit;
static int corrupt_base_reply;
static int fake_batch_limit;
static size_t fake_image_bytes;
enum fake_image_mode { IMAGE_NORMAL, IMAGE_FORMAT_ZERO, IMAGE_EMPTY, IMAGE_AUDIO };
static enum fake_image_mode fake_image_mode;

/* Ordered trace of every transport sink: audio chunks and wire frames share
 * one log so "chunks before the 114" is observable. */
static char event_log[256][80];
static unsigned event_log_count;
static void log_event(const char *fmt, ...)
{
    assert(event_log_count < sizeof event_log / sizeof event_log[0]);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(event_log[event_log_count], sizeof event_log[0], fmt, ap);
    va_end(ap);
    ++event_log_count;
}

static unsigned audio_calls;
static int audio_fail_at; /* 1-based audio-send call to reject; 0 = success */
static char audio_id[8][32];
static uint32_t audio_key[8], audio_format[8];
static size_t audio_length[8];

/* Root-provenance observation at the three dispatch milestones.  These only
 * read host state; they do not consume or invalidate the root. */
static int trace_publish_proof;
static int proof_at_audio;
static int proof_at_114;
static int proof_at_snapshot;
static int wire_114_seen;
static int publish_fail_after_114;

static void make_cmw(UTFCHAR *units, const unsigned char *bytes, size_t n)
{
    units[0] = (UTFCHAR)(0x1000 + (n >> 15));
    units[1] = (UTFCHAR)(0x1000 + (n & 0x7fff));
    size_t payload = (n * 8 + 14) / 15;
    assert(payload + 2 <= 32768);
    for (size_t u = 0; u < payload; ++u) {
        uint32_t packed = 0;
        for (unsigned k = 0; k < 15; ++k) {
            size_t bit = u * 15 + k;
            if (bit >= n * 8) break;
            if ((bytes[bit / 8] >> (7 - bit % 8)) & 1u)
                packed |= 1u << (14 - k);
        }
        units[2 + u] = (UTFCHAR)(0x1000 + packed);
    }
}

static void fake_aux_get(IMInputEvent *event)
{
    IMAuxDrawCallbackStruct *req = event->auxget.fromaux;
    assert(req && req->aux_index == 1 && req->count_integer_values >= 7);
    assert(req->count_string_values == 1 && req->string_values);
    const int *in = req->integer_values;
    assert((uint32_t)in[2] == 0x8c200011u && in[3] != 0 && in[4] >= 1);
    int count = in[4];
    assert((unsigned)count <= RAWDIC_BATCH_KEYS);
    ++aux_calls;
    if ((unsigned)count > aux_max_keys) aux_max_keys = (unsigned)count;
    int has_base = 0;
    for (int i = 0; i < count; ++i)
        if (in[5 + 2 * i] == 4 && in[6 + 2 * i] == 0) has_base = 1;
    if (!has_base) ++aux_without_base;
    if ((unsigned)count > RAWDIC_REQUEST_LIMIT) ++aux_over_limit;
    raw_ints[0] = 5 + 4 * count;
    raw_ints[2] = (int)0x8c300011u;
    raw_ints[3] = 0;
    raw_ints[4] = count;
    raw_texts[0] = req->string_values[0];
    int cursor = 1;
    for (int i = 0; i < count; ++i) {
        int type = in[5 + 2 * i], key = in[6 + 2 * i];
        int format = 0, segs = 0;
        unsigned char bytes[32768] = {0};
        size_t n = 0;
        if (type == 4 && key == 0) {
            format = corrupt_base_reply ? 1 : 0; segs = 1;
        } else if (type == 3 && key < 16) {
            assert(resource_mode & 1);
            format = 1; segs = 1; n = 1; bytes[0] = (unsigned char)(0x40 + key);
            if(fake_image_bytes) {
                n=fake_image_bytes;
                for(size_t b=0;b<n;b++)bytes[b]=(unsigned char)(b+key);
            }
            if (fake_image_mode == IMAGE_FORMAT_ZERO) { format = 0; n = 0; }
            else if (fake_image_mode == IMAGE_EMPTY) n = 0;
            else if (fake_image_mode == IMAGE_AUDIO) {
                format = 17; n = 4;
                bytes[0]=0xff;bytes[1]=0xf3;bytes[2]=0x80;bytes[3]=0;
            }
        } else if (type == 3) {
            assert(resource_mode & 2);
            format = 17; segs = 1; n = 4;
            bytes[0] = 0xff; bytes[1] = 0xf3; bytes[2] = 0x80; bytes[3] = 0x00;
        } else {
            assert(0);
        }
        raw_ints[5 + 4 * i] = type;
        raw_ints[6 + 4 * i] = key;
        raw_ints[7 + 4 * i] = format;
        raw_ints[8 + 4 * i] = segs;
        if (n || (type == 3 && key < 16 && fake_image_mode == IMAGE_EMPTY)) {
            make_cmw(raw_cmw[i], bytes, n);
            raw_texts[cursor] = (IMText){.encoding=UTF16_CODESET,
                .char_length=(int)(2 + (n * 8 + 14) / 15)};
            raw_texts[cursor].text.utf_chars = raw_cmw[i];
        } else {
            raw_texts[cursor] = (IMText){.encoding=UTF16_CODESET, .char_length=0};
        }
        ++cursor;
    }
    raw_texts[cursor] = (IMText){.encoding=UTF16_CODESET};
    raw_ints[1] = cursor + 1;
    raw_reply = (IMAuxDrawCallbackStruct){
        .aux_name = "jp.co.justsystem.atokx3.BasicAux",
        .aux_index = 1,
        .count_integer_values = 5 + 4 * count,
        .integer_values = raw_ints,
        .count_string_values = cursor + 1,
        .string_values = raw_texts};
    event->auxget.toaux = &raw_reply;
    if (behavior == B_RESOURCE_INPUT_MUTATE && S->ui.preedit.data)
        S->ui.preedit.data[0] = 'z';
    if (behavior == B_RESOURCE_OUTPUT) {
        static UTFCHAR units[1] = {'x'};
        IMText commit = {.encoding=UTF16_CODESET,.char_length=1};
        commit.text.utf_chars = units;
        S->ui.output(S->ui.user, ATOK_COMMIT, &commit);
    }
}

static const char *setup_body[PROVIDER_MAX];

static void emit_window_action(void)
{
    int ints[] = {4, 0, (int)0x8c100001u, 0};
    IMAuxDrawCallbackStruct draw = {"jp.co.justsystem.atokx3.BasicAux", 1, 4, ints, 0, NULL};
    assert(atok_adapter_instruction(&S->ui, IMM_AUX_DRAW_2, &draw) == 1);
}

static void install_slots(void)
{
    atok_adapter *a = &S->ui;
    a->electronic_count = provider_count;
    for (int slot = 0; slot < provider_count; ++slot) {
        int provider = order[slot];
        a->electronic_paths[slot] = prov_path[provider];
        a->electronic_names[slot] = prov_name[provider];
        a->electronic_raw_enabled[slot] = 1;
    }
    if (a->electronic_selected < 0 || a->electronic_selected >= provider_count)
        a->electronic_selected = 0;
}

static void fake_send_event(iml_session session, IMInputEvent *event)
{
    if (event && event->type == IM_EventAuxGet) {
        assert(session == &S->le);
        fake_aux_get(event);
        return;
    }
    if (event && event->type==IM_EventKeyList) {
        ++key_events;
        if (session==&S->le && event->keylist.n_key==1 &&
            event->keylist.keylist[0].keyCode==27) {
            S->ui.focused=1;
            S->ui.visible=S->ui.total=S->ui.ordinal=0;
            S->ui.page_count=S->ui.page_ordinal=S->ui.page_start=0;
            S->ui.preedit.length=0;
            S->ui.electronic_key_active=0;
            S->ui.electronic_selected=-1;
            S->ui.electronic_heading.length=0;
            S->ui.electronic_body.length=0;
            S->ui.electronic_lookup_prefix.length=0;
        }
        return;
    }
    ++event_calls;
    if(event && event->aux.aux && event->aux.aux->integer_values &&
       event->aux.aux->count_integer_values==6 &&
       (uint32_t)event->aux.aux->integer_values[2]==0x81001001u) {
        IMAuxDrawCallbackStruct *prep=event->aux.aux;
        assert(session==&S->le&&prep->integer_values[4]==17);
        if(behavior==B_ROTATE_PREFIX) {
            S->ui.electronic_lookup_prefix.length=1;
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision;
            emit_window_action();
        }
        return;
    }
    assert(session == &S->le && event && event->type == IM_EventAux);
    IMAuxDrawCallbackStruct *aux = event->aux.aux;
    assert(aux && aux->aux_index == 1);
    assert(aux->aux_name && !strcmp(aux->aux_name, "jp.co.justsystem.atokx3.BasicAux"));
    assert(aux->count_integer_values == 5 && aux->count_string_values == 1);
    const int *v = aux->integer_values;
    assert(v[0] == 5 && v[1] == 1 && (uint32_t)v[2] == 0x8c000002u && v[3] != 0);
    assert(v[4] >= 0 && v[4] < S->ui.electronic_count);
    const IMText *path = &aux->string_values[0];
    if (expected_event_path) assert(path->text.utf_chars == expected_event_path);
    const atok_text *current = &S->ui.electronic_paths[v[4]];
    assert(path->encoding == UTF16_CODESET && path->char_length >= 1 && current->data &&
           current->length == (size_t)path->char_length &&
           !memcmp(current->data, path->text.utf_chars, current->length * sizeof(UTFCHAR)));

    int provider = order[v[4]];
    if (behavior == B_RESTORE_REFUSE && event_calls == 4) return;
    if (behavior == B_ROTATE_SLOT || behavior == B_ROTATE_PREFIX) {
        int tmp=order[0];order[0]=order[v[4]];order[v[4]]=tmp;
        install_slots();
        S->ui.electronic_selected=0;
    } else S->ui.electronic_selected = v[4];
    S->ui.electronic_body = prov_body[provider];
    if (behavior == B_ROTATE_PREFIX) S->ui.electronic_lookup_prefix.length=0;
    ++S->ui.electronic_metadata_revision;
    ++S->ui.electronic_body_revision;

    if (behavior == B_SELECT_BAD && event_calls == 1) {
        S->ui.electronic_body = (atok_text){S->ui.electronic_body.data, 0};
        emit_window_action();
        return;
    }
    if ((behavior == B_INPUT_MUTATE || behavior == B_OUTPUT_INPUT_MUTATE) &&
        event_calls == 1 && S->ui.preedit.data)
        S->ui.preedit.data[0] = 'z';
    if ((behavior == B_OUTPUT_RAW || behavior == B_OUTPUT_INPUT_MUTATE) &&
        (behavior == B_OUTPUT_INPUT_MUTATE ? event_calls == 1 : event_calls == commit_at_event) &&
        S->ui.output) {
        static UTFCHAR units[2] = {'C', 'X'};
        IMText commit = {.encoding = UTF16_CODESET, .char_length = 2};
        commit.text.utf_chars = units;
        S->ui.output(S->ui.user, ATOK_COMMIT, &commit);
    }
    if (behavior == B_OUTPUT_COMMIT && event_calls == commit_at_event) {
        static UTFCHAR units[2] = {'C', 'X'};
        IMText commit = {.encoding = UTF16_CODESET, .char_length = 2};
        commit.text.utf_chars = units;
        assert(atok_adapter_instruction(&S->ui, IMM_COMMIT, &commit) == 1);
    }
    emit_window_action();
}

static void *cleanup(iml_session session)
{
    assert(session == &sessions[0].le || session == &sessions[1].le);
    ++cleanup_calls;
    return NULL;
}

/* Mirrors main.c's output gate: while a dictionary query scope is active every
 * COMMIT/FORWARD is dropped there and recorded, never relayed to the client. */
static int observed_output;
static void probe_output(void *user, atok_output_kind kind, const void *data)
{
    (void)user; (void)kind; (void)data;
    ++output_events;
    if (worker_dictionary_query_active()) { worker_dictionary_note_output(); ++observed_output; }
}

/* fake worker_dictionary_ops: the same shape the worker's table provides */
static int op_valid_text(const atok_text *t)
{
    if (!t || t->length > 32768 || (t->length && !t->data)) return 0;
    for (size_t i = 0; i < t->length; i++) {
        uint32_t c = t->data[i];
        if (!c) return 0;
        if (c >= 0xd800 && c <= 0xdbff) {
            if (++i >= t->length || t->data[i] < 0xdc00 || t->data[i] > 0xdfff) return 0;
        } else if (c >= 0xdc00 && c <= 0xdfff) return 0;
    }
    return 1;
}
static int op_text_equal(const atok_text *a, const atok_text *b)
{
    return a && b && a->length == b->length &&
           (!a->length || (a->data && b->data &&
            !memcmp(a->data, b->data, a->length * sizeof(UTFCHAR))));
}
static int op_copy_text(const atok_text *s, atok_text *d)
{
    if (!s || !d || !op_valid_text(s)) return -1;
    d->data = calloc(s->length + 1, sizeof(UTFCHAR));
    if (!d->data) return -1;
    if (s->length) memcpy(d->data, s->data, s->length * sizeof(UTFCHAR));
    d->length = s->length;
    return 0;
}
static int op_read_title(atok_text *name, const atok_text *path)
{
    (void)path;
    free(name->data);
    *name = ascii_text("TT");
    return 1;
}
static uint64_t op_detail_hash(const atok_adapter *a) { (void)a; return 1; }
static int op_diag(void) { return 0; }
static uint32_t op_request_id(void) { static uint32_t id = 1; return id++; }
static int op_decode_rawdic(const uint32_t *integers, size_t integer_count,
                            const aux_value *values, size_t string_count,
                            const uint16_t *path, size_t path_length,
                            const rawdic_key *keys, size_t key_count,
                            size_t max_bytes, rawdic_result *decoded)
{
    if (fake_batch_limit && key_count > 2) return RAWDIC_LIMIT;
    return rawdic_decode_reply(integers, integer_count, values, string_count,
                               path, path_length, keys, key_count, max_bytes,
                               decoded);
}
static int op_send_audio(uint32_t s, const char *d, uint32_t k, uint32_t f,
                         const unsigned char *p, size_t n)
{
    assert(s == 7 && d && p && n);
    unsigned call = audio_calls++;
    if (call < sizeof audio_id / sizeof audio_id[0]) {
        snprintf(audio_id[call], sizeof audio_id[call], "%s", d);
        audio_key[call] = k; audio_format[call] = f; audio_length[call] = n;
    }
    log_event("audio:%s:%u:%u:%zu", d, k, f, n);
    if (trace_publish_proof && S && S->span_link_root.valid) proof_at_audio = 1;
    if (audio_fail_at && (int)audio_calls >= audio_fail_at) return -1;
    return 0;
}
static void op_send_message(uint32_t t, uint32_t s, const void *p, uint32_t n)
{(void)t; (void)s; (void)p; (void)n; ++output_events; }
static int op_ordinary_session(uint32_t id) { return id == S->id; }
static uint32_t wire_types[16], wire_sessions[16], wire_requests[16];
static unsigned wire_count;
static unsigned char wire_payloads[16][WIRE_MAX];
static uint32_t wire_lengths[16];
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p, uint32_t v)
{ p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v; }
int wire_send(int fd, uint32_t type, uint32_t req, uint32_t sid,
              const void *data, uint32_t n)
{
    (void)fd;
    assert(wire_count < 16 && n <= sizeof wire_payloads[0]);
    log_event("wire:%u", type);
    if (trace_publish_proof && type == W_CURRENT_SPAN_CACHE_REPLY) {
        wire_114_seen = 1;
        if (S && S->span_link_root.valid) proof_at_114 = 1;
    }
    if (trace_publish_proof && type == W_SNAPSHOT &&
        S && S->span_link_root.valid) proof_at_snapshot = 1;
    wire_types[wire_count]=type; wire_requests[wire_count]=req;
    wire_sessions[wire_count]=sid; wire_lengths[wire_count]=n;
    if (n) memcpy(wire_payloads[wire_count],data,n);
    ++wire_count;
    /* Test-only injection: make the post-114 publish fail while the wire
     * frame above has already been accepted. */
    if (publish_fail_after_114 && type == W_CURRENT_SPAN_CACHE_REPLY && S)
        S->output_sequence_overflow = 1;
    return 0;
}
static char *op_utf8(const UTFCHAR *s, size_t n)
{
    char *p = malloc(n + 1);
    if (!p) return NULL;
    for (size_t i = 0; i < n; i++) { if (s[i] > 0x7f) { free(p); return NULL; } p[i] = (char)s[i]; }
    p[n] = 0;
    return p;
}
static int op_read_profile(dicset_profile **p, int native) { (void)native; *p = (dicset_profile *)1; return 0; }
static worker_dictionary_ops g_ops;

static void setup(int count, const int *slot_order, int selected_provider)
{
    memset(&sessions[0], 0, sizeof sessions[0]);
    S = &sessions[0];
    S->id = 7;
    atok_adapter_init(&S->ui, probe_output, &S->ui);
    g_ops = (worker_dictionary_ops){0};
    g_ops.valid_text = op_valid_text; g_ops.text_equal = op_text_equal;
    g_ops.ordinary_session = op_ordinary_session;
    g_ops.copy_text = op_copy_text; g_ops.read_title = op_read_title;
    g_ops.detail_state_hash = op_detail_hash; g_ops.diag_enabled = op_diag;
    g_ops.request_id = op_request_id; g_ops.send_audio_chunks = op_send_audio;
    g_ops.send_message = op_send_message; g_ops.read_profile = op_read_profile;
    g_ops.utf8_from_units = op_utf8; g_ops.decode_rawdic = op_decode_rawdic;
    event_calls = cleanup_calls = output_events = observed_output = key_events = 0;
    event_log_count = 0;
    audio_calls = 0; audio_fail_at = 0; resource_mode = 0;
    aux_calls = aux_max_keys = aux_without_base = aux_over_limit = 0;
    corrupt_base_reply = 0;
    fake_batch_limit = 0;
    fake_image_bytes = 0;
    fake_image_mode = IMAGE_NORMAL;
    memset(audio_id, 0, sizeof audio_id);
    memset(audio_key, 0, sizeof audio_key);
    memset(audio_format, 0, sizeof audio_format);
    memset(audio_length, 0, sizeof audio_length);
    trace_publish_proof = 0;
    proof_at_audio = proof_at_114 = proof_at_snapshot = 0;
    wire_114_seen = 0;
    publish_fail_after_114 = 0;
    tracked_abort_calls = tracked_abort_active_calls = 0;
    tracked_abort_owned_mask = 0;
    force_schema2_render_failure = 0;
    owned_count = 0;
    behavior = B_NORMAL;
    commit_at_event = 1;
    expected_event_path = NULL;
    provider_count = count;
    for (int i = 0; i < PROVIDER_MAX; i++) order[i] = slot_order[i];
    for (int i = 0; i < PROVIDER_MAX; i++) {
        char buf[16];
        snprintf(buf, sizeof buf, "/D%d.DRT", i); prov_path[i] = ascii_text(buf);
        snprintf(buf, sizeof buf, "D%d", i); prov_name[i] = ascii_text(buf);
        if (setup_body[i]) prov_body[i] = ascii_text(setup_body[i]);
        else { snprintf(buf, sizeof buf, "B%d", i); prov_body[i] = ascii_text(buf); }
    }
    atok_adapter *a = &S->ui;
    a->focused = 1; a->caret = 1;
    a->preedit = ascii_text("ab");
    a->preedit_feedback = owned_alloc(2 * sizeof(uint32_t));
    a->preedit_feedback[0] = 1; a->preedit_feedback[1] = 2;
    a->electronic_heading = ascii_text("ax");
    a->electronic_lookup_prefix = ascii_text("a");
    a->electronic_metadata_revision = 10;
    a->electronic_body_revision = 20;
    install_slots();
    int slot = 0;
    for (int i = 0; i < provider_count; i++) if (order[i] == selected_provider) slot = i;
    a->electronic_selected = slot;
    a->electronic_body = prov_body[selected_provider];
    /* first span: no published Query19 identity for this session */
    worker_dictionary_identity_clear(worker_dictionary_identity_slot(S));
    fake_methods = (if_methods_t){0};
    fake_methods.if_SendEvent = fake_send_event;
    methods = &fake_methods;
    callbacks.iml_delete = cleanup;
    atok_adapter_key_transaction_begin(&S->ui);
    S->ui.electronic_key_observed = 7;
    atok_adapter_key_transaction_finish(&S->ui, 1);
    assert(S->ui.electronic_key_granted);
}
/* ---- schema-2 CURRENT_SPAN resources + audio RED ---------------------- */

static void teardown(host_correction_capture *c);

typedef struct {
    uint32_t type, key, format, data_length;
    char text[64];
    unsigned char data[32];
} item114;
typedef struct {
    char id[32], name[64], body[4096];
    uint32_t state, count, omitted;
    item114 items[128];
} entry114;

static int read_text114(const unsigned char *p, size_t n, size_t *off,
                        char *out, size_t cap)
{
    if (*off + 4 > n) return -1;
    uint32_t units = wire_u32(p + *off); *off += 4;
    if (units + 1 > cap || *off + 2 * (size_t)units > n) return -1;
    for (uint32_t i = 0; i < units; ++i) out[i] = (char)p[*off + 2 * i + 1];
    out[units] = 0; *off += 2 * (size_t)units;
    return 0;
}

static int read_item114(const unsigned char *p, size_t n, size_t *off, item114 *it)
{
    if (*off + 16 > n) return -1;
    it->type = wire_u32(p + *off); it->key = wire_u32(p + *off + 4);
    it->format = wire_u32(p + *off + 8); *off += 12;
    if (read_text114(p, n, off, it->text, sizeof it->text) < 0) return -1;
    if (*off + 4 > n) return -1;
    it->data_length = wire_u32(p + *off); *off += 4;
    if (*off + it->data_length > n) return -1;
    size_t copy=it->data_length<sizeof it->data?it->data_length:sizeof it->data;
    if(copy)memcpy(it->data,p+*off,copy);
    *off += it->data_length;
    return 0;
}

static int parse_114(const unsigned char *p, size_t n, uint32_t *selected,
                     uint32_t *count, entry114 *entries)
{
    if (n < 12 || wire_u32(p) != 2) return -1;
    size_t off = 4;
    char title[64];
    if (read_text114(p, n, &off, title, sizeof title) < 0) return -1;
    (void)title;
    if (off + 8 > n) return -1;
    *selected = wire_u32(p + off); off += 4;
    *count = wire_u32(p + off); off += 4;
    if (*count < 1 || *count > 4) return -1;
    for (uint32_t i = 0; i < *count; ++i) {
        entry114 *e = &entries[i];
        if (read_text114(p, n, &off, e->id, sizeof e->id) < 0 ||
            read_text114(p, n, &off, e->name, sizeof e->name) < 0 ||
            read_text114(p, n, &off, e->body, sizeof e->body) < 0) return -1;
        if (off + 12 > n) return -1;
        e->state = wire_u32(p + off);
        e->count = wire_u32(p + off + 4);
        e->omitted = wire_u32(p + off + 8);
        off += 12;
        if (e->count > 128) return -1;
        for (uint32_t j = 0; j < e->count; ++j)
            if (read_item114(p, n, &off, &e->items[j]) < 0) return -1;
    }
    return off == n ? 0 : -1;
}

static int first_event(const char *prefix)
{
    for (unsigned i = 0; i < event_log_count; ++i)
        if (!strncmp(event_log[i], prefix, strlen(prefix))) return (int)i;
    return -1;
}

static const char markup_images_audio[] =
    "<IMG source=5 /><IMG source=6 /><SOUND source=17 type=MP3 />";
static const char markup_audio17[] = "<SOUND source=17 type=MP3 />";

static const host_span_link_publish_token publish_ok_token = {
    HOST_SPAN_LINK_PUBLISH_TOKEN_MAGIC, HOST_SPAN_LINK_Q26_STATUS_OK, 1, 1, 1
};

/* Seed one provenance root for the current fixture session.  Capture begin
 * consumes the KEY grant, so publish is the only remaining caller. */
static int seed_link_root(void)
{
    host_correction_capture proof = {0};
    if (host_correction_capture_begin(S, &proof) < 0) return -1;
    int rc = host_span_link_publish_root(S, &proof, &publish_ok_token);
    host_correction_clear(&proof);
    return rc;
}

static void regrant_span(void)
{
    atok_adapter_key_transaction_begin(&S->ui);
    S->ui.electronic_key_observed = 7;
    atok_adapter_key_transaction_finish(&S->ui, 1);
}

static int run_cache2_dispatch(uint32_t request_id_value, uint32_t flags)
{
    unsigned char payload[8] = {0,0,0,2,0,0,0,0};
    payload[7] = (unsigned char)flags;
    wire_message request = {W_QUERY_CURRENT_SPAN_CACHE, request_id_value, 7, 8,
                            payload};
    return dispatch(&request);
}

/* One shared driver.  want_114<0 means "must not be sent"; want_114>=0 is
 * the expected number of entries in the 114. */
static int dispatch_audio_case(const char *name, const char *body0,
                               const char *body1, int fail_audio,
                               int want_audio_calls, int want_114)
{
    int ord[4] = {0, 1, 2, 3};
    setup_body[0] = body0; setup_body[1] = body1;
    setup(2, ord, 1);
    setup_body[0] = setup_body[1] = NULL;
    dictionary_ops = g_ops;
    S->ui.output = worker_dispatch_output; S->ui.user = S;
    resource_mode = 3; audio_fail_at = fail_audio;
    peer = 1; request_id = 101; gui_role[0] = ROLE_NORMAL; wire_count = 0;
    trace_publish_proof = !strcmp(name, "dispatch-schema2-publish-success") ||
                          !strcmp(name, "dispatch-schema2-publish-fail-after-114");
    publish_fail_after_114 =
        !strcmp(name, "dispatch-schema2-publish-fail-after-114");
    unsigned char payload[8] = {0,0,0,2,0,0,0,0};
    wire_message request = {W_QUERY_CURRENT_SPAN_CACHE,101,7,8,payload};
    int rc = dispatch(&request);

    int ok = rc == 0;
    int reply_count = 0, parse_ok = 1;
    uint32_t selected = 0, count = 0;
    entry114 entries[4];
    memset(entries, 0, sizeof entries);
    for (unsigned i = 0; i < wire_count; ++i) {
        if (wire_types[i] != W_CURRENT_SPAN_CACHE_REPLY) continue;
        ++reply_count;
        if (reply_count > 1) parse_ok = 0;
        if (parse_114(wire_payloads[i], wire_lengths[i], &selected, &count,
                      entries) < 0) parse_ok = 0;
    }
    int audio_index = first_event("audio:");
    int wire_index = first_event("wire:114");

    if (want_114 < 0) {
        ok = ok && reply_count == 0 && audio_calls == (unsigned)want_audio_calls;
        int error_seen = 0;
        for (unsigned i = 0; i < wire_count; ++i)
            if (wire_types[i] == W_ERROR) error_seen = 1;
        ok = ok && error_seen && wire_count >= 1 &&
             wire_types[wire_count - 1] == W_DONE;
        if (!ok)
            fprintf(stderr, "RED %s: no-114 expectation rc=%d audio_calls=%u "
                    "reply_count=%d wire=%u error=%d\n", name, rc, audio_calls,
                    reply_count, wire_count, error_seen);
        teardown(NULL);
        return ok ? 0 : 1;
    }

    ok = ok && reply_count == 1 && parse_ok && (int)count == want_114;
    ok = ok && selected == 1;
    ok = ok && audio_calls == (unsigned)want_audio_calls;
    ok = ok && audio_index >= 0 && wire_index > audio_index;
    if (!ok) {
        fprintf(stderr, "RED %s: rc=%d audio_calls=%u (want %d) reply=%d "
                "parse=%d count=%u (want %d) order=%d/%d wire=%u\n",
                name, rc, audio_calls, want_audio_calls, reply_count, parse_ok,
                count, want_114, audio_index, wire_index, wire_count);
        teardown(NULL);
        return 1;
    }
    if (want_114 == 2 && !strcmp(body1, markup_images_audio)) {
        /* Entry 1 is the selected provider, and carries the images + audio. */
        const entry114 *e = &entries[1];
        int shape = !strcmp(e->id, "span-only:1") && e->state == 1 &&
            e->omitted == 0 && e->count == 4;
        shape = shape && e->items[0].type == 4 && e->items[0].key == 0 &&
            e->items[0].format == 0 && e->items[0].data_length == 0;
        shape = shape && e->items[1].type == 3 && e->items[1].key == 5 &&
            e->items[1].format == 1 && e->items[1].data_length == 1 &&
            e->items[1].data[0] == 0x45;
        shape = shape && e->items[2].type == 3 && e->items[2].key == 6 &&
            e->items[2].format == 1 && e->items[2].data_length == 1 &&
            e->items[2].data[0] == 0x46;
        shape = shape && e->items[3].type == 3 && e->items[3].key == 17 &&
            e->items[3].format == 17 && e->items[3].data_length == 0 &&
            e->items[3].text[0] == 0;
        shape = shape && !strcmp(audio_id[0], "span-only:1") &&
            audio_key[0] == 17 && audio_format[0] == 17 && audio_length[0] == 4;
        if (!shape) {
            fprintf(stderr, "RED %s: entry 1 shape id=%s state=%u count=%u "
                    "omitted=%u items=%u/%u/%u/%u audio=%s:%u:%u:%zu\n",
                    name, e->id, e->state, e->count, e->omitted,
                    e->count > 0 ? e->items[0].type : 0,
                    e->count > 1 ? e->items[1].type : 0,
                    e->count > 2 ? e->items[2].type : 0,
                    e->count > 3 ? e->items[3].type : 0,
                    audio_id[0], audio_key[0], audio_format[0], audio_length[0]);
            ok = 0;
        }
    }
    if (want_114 == 2 && !strcmp(body0, markup_audio17) &&
        !strcmp(body1, markup_audio17)) {
        /* Same key, different entries: identity is (entry id, key). */
        int shape = !strcmp(entries[0].id, "span-only:0") &&
            !strcmp(entries[1].id, "span-only:1") && audio_calls == 2;
        shape = shape && !strcmp(audio_id[0], "span-only:0") &&
            !strcmp(audio_id[1], "span-only:1") &&
            audio_key[0] == 17 && audio_key[1] == 17;
        for (int e = 0; shape && e < 2; ++e) {
            int declared = 0;
            for (uint32_t j = 0; j < entries[e].count; ++j)
                if (entries[e].items[j].type == 3 && entries[e].items[j].key == 17 &&
                    entries[e].items[j].format == 17 &&
                    entries[e].items[j].data_length == 0) ++declared;
            shape = declared == 1;
        }
        if (!shape) {
            fprintf(stderr, "RED %s: same-key isolation ids=%s/%s decl=%u/%u\n",
                    name, audio_id[0], audio_id[1], entries[0].count,
                    entries[1].count);
            ok = 0;
        }
    }
    if (!strcmp(name, "dispatch-schema2-publish-success") ||
        !strcmp(name, "dispatch-schema2-publish-fail-after-114")) {
        int inject_failure =
            !strcmp(name, "dispatch-schema2-publish-fail-after-114");
        int error_count = 0;
        for (unsigned i = 0; i < wire_count; ++i)
            if (wire_types[i] == W_ERROR) ++error_count;
        int timing = !proof_at_audio && !proof_at_114 && wire_114_seen &&
                     reply_count == 1 && error_count == 0;
        host_correction_capture link = {0};
        if (inject_failure) {
            /* The wire 114 is already accepted; only the link publication
             * fails.  The caller must not turn that into a later ERROR. */
            int published = S->span_link_root.valid;
            int captured = host_span_link_capture_root(S, &link) == 0 &&
                           link.active;
            int ok_case = timing && !published && !captured;
            if (!ok_case)
                fprintf(stderr, "RED %s: delivered 114 changed by publish "
                        "failure timing=%d published=%d captured=%d\n",
                        name, timing, published, captured);
            ok = ok && ok_case;
            S->output_sequence_overflow = 0;
        } else {
            int published = S->span_link_root.valid;
            int snapshot_proof = proof_at_snapshot;
            host_correction_capture other_link = {0};
            host_session *other = &sessions[1];
            memset(other, 0, sizeof *other);
            other->id = 8;
            int isolated =
                host_span_link_capture_root(other, &other_link) < 0 &&
                !other_link.active;
            memset(other, 0, sizeof *other);
            int captured = published &&
                           host_span_link_capture_root(S, &link) == 0 &&
                           link.active;
            host_correction_capture second = {0};
            int one_shot = host_span_link_capture_root(S, &second) < 0 &&
                           !S->span_link_root.valid;
            /* An aborted capture is not a proof and cannot publish. */
            regrant_span();
            host_correction_capture aborted = {0};
            int began = host_correction_capture_begin(S, &aborted) == 0;
            host_correction_abort_real(S, &aborted);
            int aborted_reject = began && !aborted.active &&
                host_span_link_publish_root(S, &aborted,
                                            &publish_ok_token) < 0;
            int ok_case = timing && published && snapshot_proof && isolated &&
                          captured && one_shot && aborted_reject;
            if (!ok_case) {
                fprintf(stderr, "RED %s: root publication contract failed "
                        "timing=%d published=%d snapshot=%d isolated=%d "
                        "captured=%d one_shot=%d abort_reject=%d\n",
                        name, timing, published, snapshot_proof, isolated,
                        captured, one_shot, aborted_reject);
            }
            ok = ok && ok_case;
            host_correction_clear(&link);
            host_correction_clear(&second);
        }
    }
    int abort_contract = tracked_abort_calls == 1 &&
        tracked_abort_active_calls == 1 &&
        (tracked_abort_owned_mask & 0x0fu) == 0x0fu;
    if (!abort_contract)
        fprintf(stderr, "RED %s: capture abort not observed in plain fixture "
                "calls=%u active=%u owned=0x%x\n", name, tracked_abort_calls,
                tracked_abort_active_calls, tracked_abort_owned_mask);
    ok = ok && abort_contract;
    if (!ok) fprintf(stderr, "RED %s: contract failed\n", name);
    teardown(NULL);
    return ok ? 0 : 1;
}

static int dispatch_schema2_resources(void)
{ return dispatch_audio_case("dispatch-schema2-resources", "B0",
                             markup_images_audio, 0, 1, 2); }
static int dispatch_schema2_publish_success(void)
{ return dispatch_audio_case("dispatch-schema2-publish-success", "B0",
                             markup_images_audio, 0, 1, 2); }
static int dispatch_schema2_publish_fail_after_114(void)
{ return dispatch_audio_case("dispatch-schema2-publish-fail-after-114", "B0",
                             markup_images_audio, 0, 1, 2); }

enum publish_invalidate_kind {
    PI_GRANT_CONSUMED, PI_CAPTURE_DRIFT, PI_RENDER, PI_AUDIO, PI_SELECT,
    PI_INPUT, PI_OUTPUT, PI_REPLACE
};

/* Seed a previous root, then run one q26 query.  The grant-consumed case
 * deliberately does not re-arm the one-shot KEY grant; capture-drift instead
 * re-arms it and then makes capture reject real adapter drift.  Every
 * non-replacement case must leave the old root invalid; replacement must
 * expose the old root to neither audio nor 114 and publish only the new one. */
static int publish_invalidate_case(enum publish_invalidate_kind kind,
                                   const char *label)
{
    int ord[4] = {0, 1, 2, 3};
    const char *body = "B1";
    if (kind == PI_AUDIO || kind == PI_RENDER) body = markup_images_audio;
    else if (kind == PI_INPUT || kind == PI_OUTPUT || kind == PI_REPLACE)
        body = markup_audio17;
    setup_body[0] = "B0"; setup_body[1] = body;
    setup(2, ord, 1);
    setup_body[0] = setup_body[1] = NULL;
    dictionary_ops = g_ops;
    S->ui.output = worker_dispatch_output; S->ui.user = S;
    peer = 1; gui_role[0] = ROLE_NORMAL; wire_count = 0;
    resource_mode = (kind == PI_INPUT || kind == PI_OUTPUT || kind == PI_REPLACE)
        ? 2 : ((kind == PI_AUDIO || kind == PI_RENDER) ? 3 : 0);
    if (kind == PI_AUDIO) audio_fail_at = 1;
    else if (kind == PI_SELECT) behavior = B_SELECT_BAD;
    else if (kind == PI_OUTPUT) behavior = B_RESOURCE_OUTPUT;
    trace_publish_proof = kind == PI_AUDIO || kind == PI_REPLACE;
    int seeded = seed_link_root();
    uint64_t old_generation = S->span_link_generation;
    if (kind == PI_CAPTURE_DRIFT) {
        regrant_span();
        S->ui.caret = -1;
    } else if (kind != PI_GRANT_CONSUMED) {
        regrant_span();
    }
    if (kind == PI_RENDER) force_schema2_render_failure = 1;
    if (kind == PI_INPUT) behavior = B_RESOURCE_INPUT_MUTATE;
    if (kind == PI_OUTPUT) {
        /* Trigger output at the select operation, before any resource work. */
        behavior = B_OUTPUT_RAW;
        commit_at_event = 1;
        S->ui.output = worker_dispatch_output;
    }
    int rc = run_cache2_dispatch(210u + (unsigned)kind, 0);
    force_schema2_render_failure = 0;
    unsigned replies = 0, errors = 0, wire114 = 0;
    for (unsigned i = 0; i < wire_count; ++i) {
        if (wire_types[i] == W_CURRENT_SPAN_CACHE_REPLY) {
            ++replies; wire114 = 1;
        }
        if (wire_types[i] == W_ERROR) ++errors;
    }
    int root_valid = S->span_link_root.valid;
    int ok = rc == 0 && seeded == 0 && old_generation != 0;
    unsigned expected_aborts =
        kind == PI_GRANT_CONSUMED || kind == PI_CAPTURE_DRIFT ? 0u : 1u;
    int abort_contract = tracked_abort_calls == expected_aborts &&
        tracked_abort_active_calls == expected_aborts &&
        (expected_aborts == 0 || (tracked_abort_owned_mask & 0x0fu) == 0x0fu);
    ok = ok && abort_contract;
    if (!abort_contract)
        fprintf(stderr, "RED dispatch-schema2-publish[%s]: abort calls=%u "
                "active=%u owned=0x%x expected=%u\n", label,
                tracked_abort_calls, tracked_abort_active_calls,
                tracked_abort_owned_mask, expected_aborts);
    if (kind == PI_REPLACE) {
        int exposed = proof_at_audio || proof_at_114;
        ok = ok && errors == 0 && replies == 1 && wire114 &&
             root_valid && S->span_link_generation == old_generation + 1 &&
             text_matches(&S->span_link_root.snapshot.original_body,
                          markup_audio17) &&
             !exposed && proof_at_snapshot;
        if (!ok)
            fprintf(stderr, "RED dispatch-schema2-publish-invalidate[%s]: "
                    "replacement rc=%d replies=%u errors=%u root=%d gen=%llu/%llu "
                    "exposed=%d snapshot=%d\n", label, rc, replies, errors,
                    root_valid, (unsigned long long)S->span_link_generation,
                    (unsigned long long)old_generation, exposed,
                    proof_at_snapshot);
    } else {
        ok = ok && errors == 1 && replies == 0 && !wire114 && !root_valid;
        if (kind == PI_AUDIO)
            ok = ok && audio_calls == 1 && !proof_at_audio;
        if (kind == PI_RENDER)
            ok = ok && audio_calls == 0;
        if (!ok)
            fprintf(stderr, "RED dispatch-schema2-publish-invalidate[%s]: "
                    "old root survived rc=%d replies=%u errors=%u wire114=%d "
                    "root=%d audio=%u exposed=%d\n", label, rc, replies, errors,
                    wire114, root_valid, audio_calls, proof_at_audio);
    }
    if (kind == PI_OUTPUT) worker_test_set_input_quarantine(7, 0, 0);
    teardown(NULL);
    return ok ? 0 : 1;
}

static int dispatch_schema2_publish_invalidate(const char *which)
{
    if (!strcmp(which,"dispatch-schema2-publish-grant-consumed"))
        return publish_invalidate_case(PI_GRANT_CONSUMED, "grant-consumed");
    if (!strcmp(which,"dispatch-schema2-publish-capture-drift"))
        return publish_invalidate_case(PI_CAPTURE_DRIFT, "capture-drift");
    if (!strcmp(which,"dispatch-schema2-publish-render-failed"))
        return publish_invalidate_case(PI_RENDER, "render-failed");
    if (!strcmp(which,"dispatch-schema2-publish-audio-failed"))
        return publish_invalidate_case(PI_AUDIO, "audio-failed");
    if (!strcmp(which,"dispatch-schema2-publish-select-failed"))
        return publish_invalidate_case(PI_SELECT, "select-failed");
    if (!strcmp(which,"dispatch-schema2-publish-input-drift"))
        return publish_invalidate_case(PI_INPUT, "input-drift");
    if (!strcmp(which,"dispatch-schema2-publish-output-seen"))
        return publish_invalidate_case(PI_OUTPUT, "output-seen");
    if (!strcmp(which,"dispatch-schema2-publish-replaces-old-root"))
        return publish_invalidate_case(PI_REPLACE, "successful-B1");
    return 2;
}

static int dispatch_schema2_publish_empty_prefix(void)
{
    int ord[4] = {0, 1, 2, 3};
    setup_body[0] = "B0"; setup_body[1] = "B1";
    setup(2, ord, 1);
    setup_body[0] = setup_body[1] = NULL;
    /* Initial empty-prefix provenance: the heading is the reverse span. */
    S->ui.electronic_heading.length = 1; /* setup text is "ax" -> "a" */
    free(S->ui.electronic_lookup_prefix.data);
    S->ui.electronic_lookup_prefix = (atok_text){0};
    dictionary_ops = g_ops;
    S->ui.output = worker_dispatch_output; S->ui.user = S;
    peer = 1; gui_role[0] = ROLE_NORMAL; wire_count = 0;
    resource_mode = 0;
    trace_publish_proof = 1;
    int rc = run_cache2_dispatch(230, 0);
    unsigned replies = 0, errors = 0, wire114 = 0;
    for (unsigned i = 0; i < wire_count; ++i) {
        if (wire_types[i] == W_CURRENT_SPAN_CACHE_REPLY) {
            ++replies; wire114 = 1;
        }
        if (wire_types[i] == W_ERROR) ++errors;
    }
    int published = S->span_link_root.valid;
    host_correction_capture link = {0};
    int captured = published &&
                   host_span_link_capture_root(S, &link) == 0 && link.active;
    int empty = captured && !link.original_prefix.length &&
                !link.original_prefix.data;
    int timing = !proof_at_audio && !proof_at_114 && proof_at_snapshot &&
                 wire114;
    int ok = rc == 0 && errors == 0 && replies == 1 && timing && published &&
             captured && empty;
    if (!ok)
        fprintf(stderr, "RED dispatch-schema2-publish-empty-prefix: rc=%d "
                "replies=%u errors=%u wire114=%d timing=%d published=%d "
                "captured=%d empty=%d\n", rc, replies, errors, wire114, timing,
                published, captured, empty);
    host_correction_clear(&link);
    teardown(NULL);
    return ok ? 0 : 1;
}
static int dispatch_schema2_audio_fail(void)
{ return dispatch_audio_case("dispatch-schema2-audio-fail", "B0",
                             markup_images_audio, 1, 1, -1); }
static int dispatch_schema2_audio_partial(void)
{ return dispatch_audio_case("dispatch-schema2-audio-partial", markup_audio17,
                             markup_audio17, 2, 2, -1); }
static int dispatch_schema2_audio_same_key(void)
{ return dispatch_audio_case("dispatch-schema2-audio-same-key", markup_audio17,
                             markup_audio17, 0, 2, 2); }

static int correction_scopes_closed(void)
{
    return current_span_scope_id == 0 && current_span_resource_scope_id == 0 &&
           current_span_resource_path == NULL &&
           current_span_resource_path_length == 0;
}

static int dispatch_resource_fixture(const char *name, const char *body,
    int resource_flags, int corrupt_base, enum behavior run_behavior,
    int limit_batch, enum fake_image_mode image_mode,
    unsigned want_calls, unsigned want_audio, int want_reply,
    uint32_t want_state, uint32_t want_omitted, uint32_t want_count)
{
    int ord[4] = {0, 1, 2, 3};
    int two_entry_budget = !strcmp(name,"dispatch-schema2-entry-budgets");
    int real_image_collision = strstr(name,"real-image") != NULL;
    setup_body[0] = two_entry_budget ? body : "B0";
    setup_body[1] = body;
    setup(2, ord, 1);
    setup_body[0] = setup_body[1] = NULL;
    dictionary_ops = g_ops;
    S->ui.output = worker_dispatch_output; S->ui.user = S;
    resource_mode = resource_flags;
    corrupt_base_reply = corrupt_base;
    fake_batch_limit = limit_batch;
    fake_image_mode = image_mode;
    if(two_entry_budget)fake_image_bytes=25000;
    behavior = run_behavior;
    peer = 1; request_id = 101; gui_role[0] = ROLE_NORMAL; wire_count = 0;
    unsigned char payload[8] = {0,0,0,2,0,0,0,0};
    wire_message request = {W_QUERY_CURRENT_SPAN_CACHE,101,7,8,payload};
    int rc = dispatch(&request);

    unsigned replies = 0, errors = 0;
    entry114 entries[4] = {0};
    uint32_t selected = 0, count = 0;
    int parse_ok = 1;
    for (unsigned i = 0; i < wire_count; ++i) {
        if (wire_types[i] == W_ERROR) ++errors;
        if (wire_types[i] == W_CURRENT_SPAN_CACHE_REPLY) {
            ++replies;
            if (parse_114(wire_payloads[i], wire_lengths[i], &selected,
                          &count, entries) < 0) parse_ok = 0;
        }
    }
    const int want_error = !want_reply;
    int ok = rc == 0 && replies == (unsigned)want_reply &&
        errors == (unsigned)want_error && aux_calls == want_calls &&
        aux_max_keys <= RAWDIC_REQUEST_LIMIT && aux_over_limit == 0 &&
        aux_without_base == 0 && audio_calls == want_audio &&
        correction_scopes_closed();
    if (want_reply) {
        const entry114 *e = &entries[1];
        ok = ok && parse_ok && count == 2 && selected == 1 &&
             e->state == want_state && e->omitted == want_omitted &&
             e->count == want_count;
        if(two_entry_budget)
            ok = ok && entries[0].state==2&&entries[0].omitted==1&&
                 entries[0].count==4;
        if(real_image_collision) {
            int image5=0,image6=0;
            for(uint32_t j=0;j<e->count;j++) {
                const item114 *it=&e->items[j];
                if(it->type==3&&it->key==5&&it->format==1&&it->data_length==1&&
                   it->data[0]==0x45)
                    image5=1;
                if(it->type==3&&it->key==6&&it->format==1&&it->data_length==1&&
                   it->data[0]==0x46)
                    image6=1;
            }
            ok = ok && image5 && image6 && audio_calls==0;
        }
    } else {
        ok = ok && wire_count >= 2 && wire_types[wire_count - 1] == W_DONE;
    }
    if (!ok)
        fprintf(stderr, "RED %s: rc=%d reply=%u error=%u aux=%u max=%u "
                "no-base=%u audio=%u scope=%d parse=%d state=%u omitted=%u "
                "resources=%u\n", name, rc, replies, errors, aux_calls,
                aux_max_keys, aux_without_base, audio_calls,
                correction_scopes_closed(), parse_ok, entries[1].state,
                entries[1].omitted, entries[1].count);
    teardown(NULL);
    return ok ? 0 : 1;
}

static int dispatch_schema2_images_eight(void)
{
    static char body[256];
    size_t n = 0;
    for (unsigned key = 5; key < 13; ++key)
        n += (size_t)snprintf(body + n, sizeof body - n,
                              "<IMG source=%u />", key);
    return dispatch_resource_fixture("dispatch-schema2-images-eight", body,
        1, 0, B_NORMAL, 0, IMAGE_NORMAL, 2, 0, 1, 1, 0, 9);
}

static int dispatch_schema2_images_limit_split(void)
{
    static char body[256];
    size_t n = 0;
    for (unsigned key = 5; key < 13; ++key)
        n += (size_t)snprintf(body + n, sizeof body - n,
                              "<IMG source=%u />", key);
    return dispatch_resource_fixture("dispatch-schema2-images-limit-split",
        body, 1, 0, B_NORMAL, 1, IMAGE_NORMAL, 11, 0, 1, 1, 0, 9);
}

static int dispatch_schema2_entry_local_budgets(void)
{
    static char body[128];
    size_t n=0;
    for(unsigned key=5;key<9;key++)
        n+=(size_t)snprintf(body+n,sizeof body-n,"<IMG source=%u />",key);
    return dispatch_resource_fixture("dispatch-schema2-entry-budgets",body,
        1,0,B_NORMAL,0,IMAGE_NORMAL,2,0,1,2,1,4);
}

static int dispatch_schema2_invalid_image(enum fake_image_mode image_mode,
                                         const char *name)
{
    return dispatch_resource_fixture(name, "<IMG source=5 />", 1, 0,
        B_NORMAL, 0, image_mode, 1, 0, 1, 2, 1, 1);
}

static int dispatch_schema2_image_sound_key_collision(void)
{
    return dispatch_resource_fixture("dispatch-schema2-image-sound-key-collision",
        "<IMG source=17 /><SOUND source=17 type=MP3 />", 2, 0,
        B_NORMAL, 0, IMAGE_NORMAL, 2, 1, 1, 2, 1, 2);
}

static int dispatch_schema2_image_sound_real_image(int limit_split)
{
    const char *name=limit_split
        ?"dispatch-schema2-image-sound-real-image-limit-split"
        :"dispatch-schema2-image-sound-real-image";
    const char *body="<IMG source=5 /><IMG source=6 /><SOUND source=5 type=MP3 />";
    return dispatch_resource_fixture(name,body,1,0,B_NORMAL,limit_split?1:0,
        IMAGE_NORMAL,limit_split?5:2,0,1,2,1,3);
}

static int dispatch_schema2_base_missing(void)
{
    return dispatch_resource_fixture("dispatch-schema2-base-missing",
        "<IMG source=5 />", 1, 1, B_NORMAL, 0, IMAGE_NORMAL, 1, 0, 0, 0, 0, 0);
}

static int dispatch_schema2_shared_budget(void)
{
    static char body[4096];
    size_t n = 0;
    for (unsigned key = 20; key < 85; ++key)
        n += (size_t)snprintf(body + n, sizeof body - n,
                              "<SOUND source=%u type=MP3 />", key);
    return dispatch_resource_fixture("dispatch-schema2-shared-budget", body,
        2, 0, B_NORMAL, 0, IMAGE_NORMAL, 64, 63, 1, 2, 2, 64);
}

static int dispatch_schema2_input_drift_during_resources(void)
{
    return dispatch_resource_fixture("dispatch-schema2-resource-input-drift",
        markup_audio17, 2, 0, B_RESOURCE_INPUT_MUTATE, 0, IMAGE_NORMAL, 2, 0, 0, 0, 0, 0);
}

static int dispatch_schema2_output_during_resources(void)
{
    return dispatch_resource_fixture("dispatch-schema2-resource-output",
        markup_audio17, 2, 0, B_RESOURCE_OUTPUT, 0, IMAGE_NORMAL, 1, 0, 0, 0, 0, 0);
}

static size_t test_blob_item(unsigned char *p, uint32_t type, uint32_t key,
    uint32_t format, const char *text, const unsigned char *data, size_t bytes)
{
    size_t units=text?strlen(text):0;
    wire_put(p,type);wire_put(p+4,key);wire_put(p+8,format);
    wire_put(p+12,(uint32_t)units);
    size_t n=16;
    for(size_t i=0;i<units;i++){p[n++]=0;p[n++]=(unsigned char)text[i];}
    wire_put(p+n,(uint32_t)bytes);n+=4;
    if(bytes)memcpy(p+n,data,bytes);
    return n+bytes;
}

static void test_resource_result(worker_q26_tx_result *r, uint32_t state,
    uint32_t omitted, const unsigned char *items, size_t item_length,
    uint32_t item_count)
{
    memset(r,0,sizeof *r);
    r->origin=1;r->entry_count=1;r->selected_index=0;
    r->title=ascii_text("a");
    worker_q26_tx_entry *e=&r->entries[0];
    strcpy(e->public_id,"span-only:0");
    e->owned_path=ascii_text("/D0.DRT");
    e->name=ascii_text("D0");e->body=ascii_text("B0");
    e->resources_size=16+item_length;
    e->resources=calloc(1,e->resources_size);
    assert(e->resources);
    wire_put(e->resources,(uint32_t)e->resources_size);
    wire_put(e->resources+4,state);wire_put(e->resources+8,omitted);
    wire_put(e->resources+12,item_count);
    if(item_length)memcpy(e->resources+16,items,item_length);
    e->resource_count=item_count;
}

static int renderer_rejects_resource(const char *name,uint32_t state,
    uint32_t omitted,const unsigned char *items,size_t item_length,
    uint32_t item_count)
{
    worker_q26_tx_result r={0};
    unsigned char payload[4096];
    size_t out=0;
    test_resource_result(&r,state,omitted,items,item_length,item_count);
    int rc=worker_dictionary_correction_render_schema2(&r,payload,sizeof payload,&out);
    int ok=rc<0&&out==0;
    if(!ok)fprintf(stderr,"RED %s: malformed resource accepted rc=%d\n",name,rc);
    worker_dictionary_correction_result_free(&r);
    return ok?0:1;
}

static int schema2_renderer_regressions(void)
{
    unsigned char items[256],data[4]={1,2,3,4};
    size_t n=test_blob_item(items,4,0,0,NULL,NULL,0);
    n+=test_blob_item(items+n,3,5,1,NULL,NULL,0);
    if(renderer_rejects_resource("renderer-empty-image",1,0,items,n,2))return 1;
    n=test_blob_item(items,4,0,0,NULL,NULL,0);
    n+=test_blob_item(items+n,3,5,1,"x",data,1);
    if(renderer_rejects_resource("renderer-text-image",1,0,items,n,2))return 1;
    n=test_blob_item(items,4,0,0,NULL,NULL,0);
    n+=test_blob_item(items+n,3,5,17,NULL,data,sizeof data);
    if(renderer_rejects_resource("renderer-audio-image",1,0,items,n,2))return 1;
    n=test_blob_item(items,4,0,0,NULL,NULL,0);
    n+=test_blob_item(items+n,3,5,1,NULL,data,1);
    n+=test_blob_item(items+n,3,5,1,NULL,data,1);
    if(renderer_rejects_resource("renderer-duplicate-type-key",1,0,items,n,3))return 1;
    if(renderer_rejects_resource("renderer-state1-empty",1,0,NULL,0,0))return 1;
    return 0;
}

static int send_audio_declaration_mismatch(void)
{
    int ord[4]={0,1,2,3};setup(1,ord,0);
    worker_q26_tx_result r={0};
    unsigned char data[4]={0xff,0xf3,0x80,0},items[64];
    size_t n=test_blob_item(items,4,0,0,NULL,NULL,0);
    n+=test_blob_item(items+n,3,17,17,NULL,NULL,0);
    test_resource_result(&r,1,0,items,n,2);
    r.entries[0].audio=calloc(1,sizeof(*r.entries[0].audio));assert(r.entries[0].audio);
    r.entries[0].audio_count=1;
    r.entries[0].audio[0]=(worker_q26_tx_audio){
        .key=18,.format=17,.length=sizeof data,.data=malloc(sizeof data)};
    assert(r.entries[0].audio[0].data);
    memcpy(r.entries[0].audio[0].data,data,sizeof data);
    int rc=worker_dictionary_correction_send_audio(S,&r,&g_ops);
    int ok=rc<0&&audio_calls==0;
    if(!ok)fprintf(stderr,"RED send-audio-declaration-mismatch rc=%d calls=%u\n",rc,audio_calls);
    worker_dictionary_correction_result_free(&r);teardown(NULL);
    return ok?0:1;
}

static int audio_over_8m_test(int renderer_only)
{
    int ord[4]={0,1,2,3};setup(1,ord,0);
    worker_q26_tx_result r={0};
    unsigned char items[64];
    size_t n=test_blob_item(items,4,0,0,NULL,NULL,0);
    n+=test_blob_item(items+n,3,20,17,NULL,NULL,0);
    test_resource_result(&r,1,0,items,n,2);
    r.entry_count=3;
    for(uint32_t i=1;i<r.entry_count;i++) {
        worker_q26_tx_entry *e=&r.entries[i];
        snprintf(e->public_id,sizeof e->public_id,"span-only:%u",i);
        e->owned_path=ascii_text(i==1?"/D1.DRT":"/D2.DRT");
        e->name=ascii_text(i==1?"D1":"D2");
        e->body=ascii_text(i==1?"B1":"B2");
        unsigned char entry_items[64];
        size_t entry_n=test_blob_item(entry_items,4,0,0,NULL,NULL,0);
        entry_n+=test_blob_item(entry_items+entry_n,3,20+i,17,NULL,NULL,0);
        e->resources_size=16+entry_n;
        e->resources=calloc(1,e->resources_size);assert(e->resources);
        wire_put(e->resources,(uint32_t)e->resources_size);
        wire_put(e->resources+4,1);wire_put(e->resources+12,2);
        memcpy(e->resources+16,entry_items,entry_n);
        e->resource_count=2;
    }
    for(uint32_t i=0;i<3;i++) {
        worker_q26_tx_entry *e=&r.entries[i];
        e->audio=calloc(1,sizeof(*e->audio));assert(e->audio);
        e->audio_count=1;
        e->audio[0].key=20+i;e->audio[0].format=17;
        e->audio[0].length=4u*1024u*1024u;
        e->audio[0].data=calloc(1,e->audio[0].length);
        assert(e->audio[0].data);
    }
    unsigned char payload[4096];
    size_t payload_length=0;
    int render_rc=worker_dictionary_correction_render_schema2(&r,payload,
        sizeof payload,&payload_length);
    int render_ok=render_rc<0&&payload_length==0;
    int send_rc=renderer_only?-1:worker_dictionary_correction_send_audio(S,&r,&g_ops);
    int send_ok=renderer_only||(send_rc<0&&audio_calls==0);
    int ok=render_ok&&send_ok;
    if(!ok)fprintf(stderr,"RED %s render_rc=%d out=%zu send_rc=%d calls=%u\n",
        renderer_only?"render-over-8m":"send-audio-over-8m",
        render_rc,payload_length,send_rc,audio_calls);
    worker_dictionary_correction_result_free(&r);teardown(NULL);
    return ok?0:1;
}

static int send_audio_over_8m(void) { return audio_over_8m_test(0); }
static int render_over_8m(void) { return audio_over_8m_test(1); }

static int selfcheck_rawdic(void)
{
    resource_mode = 3;
    UTFCHAR path_units[1] = {'a'};
    IMText req_texts[1] = {{.encoding=UTF16_CODESET, .char_length=1,
                            .text.utf_chars=path_units}};
    int req_ints[5 + 2 * 3];
    req_ints[0] = 5 + 2 * 3; req_ints[1] = 1;
    req_ints[2] = (int)0x8c200011u; req_ints[3] = 7; req_ints[4] = 3;
    req_ints[5] = 4; req_ints[6] = 0;
    req_ints[7] = 3; req_ints[8] = 5;
    req_ints[9] = 3; req_ints[10] = 17;
    IMAuxDrawCallbackStruct req = {
        .aux_name = "jp.co.justsystem.atokx3.BasicAux", .aux_index = 1,
        .count_integer_values = 5 + 2 * 3, .integer_values = req_ints,
        .count_string_values = 1, .string_values = req_texts};
    IMInputEvent ev = {0};
    ev.auxget.type = IM_EventAuxGet; ev.auxget.fromaux = &req;
    fake_aux_get(&ev);
    rawdic_key keys[3] = {{4,0},{3,5},{3,17}};
    aux_value values[8] = {0};
    for (int i = 0; i < raw_reply.count_string_values; ++i) {
        values[i].length = (uint32_t)raw_reply.string_values[i].char_length;
        values[i].units = (uint16_t *)raw_reply.string_values[i].text.utf_chars;
    }
    rawdic_result decoded = {0};
    int rc = rawdic_decode_reply((const uint32_t *)raw_reply.integer_values,
                                 (size_t)raw_reply.count_integer_values,
                                 values, (size_t)raw_reply.count_string_values,
                                 (const uint16_t *)path_units, 1,
                                 keys, 3, 128u * 1024u, &decoded);
    int ok = rc == 0 && decoded.count == 3 &&
        decoded.items[0].key.type == 4 && decoded.items[0].text_length == 0 &&
        decoded.items[1].key.type == 3 && decoded.items[1].format == 1 &&
        decoded.items[1].data_length == 1 && decoded.items[1].data[0] == 0x45 &&
        decoded.items[2].key.type == 3 && decoded.items[2].format == 17 &&
        decoded.items[2].data_length == 4 && decoded.items[2].data[0] == 0xff &&
        decoded.items[2].data[1] == 0xf3 && decoded.items[2].data[2] == 0x80 &&
        decoded.items[2].data[3] == 0x00;
    if (!ok) fprintf(stderr, "RED selfcheck-rawdic rc=%d count=%zu "
        "i0=%u/%u/%zu i1=%u/%u/%zu/%02x i2=%u/%u/%zu/%02x\n",
        rc, decoded.count,
        decoded.items[0].key.type, decoded.items[0].format,
        decoded.items[0].text_length,
        decoded.items[1].key.type, decoded.items[1].format,
        decoded.items[1].data_length,
        decoded.items[1].data_length ? decoded.items[1].data[0] : 0,
        decoded.items[2].key.type, decoded.items[2].format,
        decoded.items[2].data_length,
        decoded.items[2].data_length ? decoded.items[2].data[0] : 0);
    rawdic_result_free(&decoded);
    return ok ? 0 : 1;
}

static int dispatch_schema2(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    dictionary_ops=g_ops;
    S->ui.output=worker_dispatch_output;
    S->ui.user=S;
    peer=1;
    request_id=91;
    gui_role[0]=ROLE_NORMAL;
    wire_count=0;
    unsigned char payload[8]={0,0,0,2,0,0,0,0};
    wire_message request={W_QUERY_CURRENT_SPAN_CACHE,91,7,8,payload};
    int rc=dispatch(&request);
    uint32_t title_units=wire_u32(wire_payloads[0]+4);
    size_t title_offset=8+2*(size_t)title_units;
    int ok=rc==0 && wire_count==3 &&
           wire_types[0]==W_CURRENT_SPAN_CACHE_REPLY &&
           wire_types[1]==W_SNAPSHOT && wire_types[2]==W_DONE &&
           wire_requests[0]==91 && wire_sessions[0]==7 &&
           wire_lengths[0]>=16 && wire_u32(wire_payloads[0])==2 &&
           title_units==1 && wire_u32(wire_payloads[0]+title_offset)==3 &&
           wire_u32(wire_payloads[0]+title_offset+4)==4 &&
           wire_u32(wire_payloads[2])==0 &&
           event_calls==4 && cleanup_calls==4;
    if (!ok)
        fprintf(stderr,"RED dispatch-schema2 rc=%d wire=%u types=%u/%u/%u req=%u sid=%u len=%u schema=%u events=%u cleanup=%u constants=%u/%u/%u\n",
                rc,wire_count,wire_types[0],wire_types[1],wire_types[2],
                wire_requests[0],wire_sessions[0],wire_lengths[0],
                wire_u32(wire_payloads[0]),event_calls,cleanup_calls,
                W_CURRENT_SPAN_CACHE_REPLY,W_SNAPSHOT,W_DONE);
    teardown(NULL);
    return ok?0:1;
}

static int dispatch_schema2_input_drift(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    dictionary_ops=g_ops;
    S->ui.output=worker_dispatch_output;
    S->ui.user=S;
    behavior=B_OUTPUT_INPUT_MUTATE;
    peer=1; request_id=92; gui_role[0]=ROLE_NORMAL; wire_count=0;
    unsigned char payload[8]={0,0,0,2,0,0,0,1};
    wire_message request={W_QUERY_CURRENT_SPAN_CACHE,92,7,8,payload};
    int rc=dispatch(&request);
    int notice=0,error=0,reply=0;
    for(unsigned i=0;i<wire_count;i++) {
        if(wire_types[i]==W_INPUT_QUARANTINED) notice=(int)i+1;
        if(wire_types[i]==W_ERROR) error=(int)i+1;
        if(wire_types[i]==W_CURRENT_SPAN_CACHE_REPLY) reply=1;
    }
    int ok=rc==0 && notice && error>notice && !reply &&
           input_is_quarantined(7) && event_calls==1 &&
           worker_dictionary_query_output_seen() &&
           wire_count==3 && wire_types[0]==W_INPUT_QUARANTINED &&
           wire_types[1]==W_ERROR && wire_types[2]==W_DONE &&
           wire_lengths[0]==8 && wire_u32(wire_payloads[0]+4)==1 &&
           wire_u32(wire_payloads[2])==E_STATE;
    host_session *other=&sessions[1];
    memset(other,0,sizeof *other);
    other->id=8;
    atok_adapter_init(&other->ui,worker_dispatch_output,other);
    other->ui.focused=1;
    gui_role[1]=ROLE_NORMAL;
    unsigned before=key_events;
    wire_count=0; request_id=93;
    unsigned char key_payload[12]={0,0,0,1,0,0,0,0,0,0,0,0};
    wire_message other_key={W_KEY,93,8,12,key_payload};
    rc=dispatch(&other_key);
    ok=ok && rc==0 && key_events==before+1 && input_is_quarantined(7) &&
       !input_is_quarantined(8);
    atok_adapter_destroy(&other->ui);
    memset(other,0,sizeof *other);
    wire_count=0; request_id=94;
    unsigned char escape_payload[12]={0,0,0,27,0,0,0xff,0x1b,0,0,0,0};
    wire_message escape={W_KEY,94,7,12,escape_payload};
    rc=dispatch(&escape);
    ok=ok && rc==0 && !input_is_quarantined(7) &&
       wire_count==3 && wire_types[0]==W_INPUT_QUARANTINED &&
       wire_types[1]==W_SNAPSHOT && wire_types[2]==W_DONE &&
       wire_u32(wire_payloads[0]+4)==2 && wire_u32(wire_payloads[2])==0;
    if(!ok)
        fprintf(stderr,"RED dispatch-schema2-input-drift rc=%d count=%u notice=%d error=%d reply=%d quarantined=%d events=%u\n",
                rc,wire_count,notice,error,reply,input_is_quarantined(7),event_calls);
    teardown(NULL);
    return ok?0:1;
}

static int dispatch_schema2_unknown_no_notice(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    dictionary_ops=g_ops; S->ui.output=worker_dispatch_output; S->ui.user=S;
    behavior=B_OUTPUT_INPUT_MUTATE;
    peer=1; request_id=96; gui_role[0]=ROLE_NORMAL; wire_count=0;
    unsigned char payload[4]={0,0,0,2};
    wire_message request={W_QUERY_CURRENT_SPAN_CACHE,96,7,4,payload};
    int rc=dispatch(&request), notice=0;
    for(unsigned i=0;i<wire_count;i++) if(wire_types[i]==W_INPUT_QUARANTINED) notice++;
    int ok=rc==0 && input_is_quarantined(7) && notice==0 &&
           wire_count==2 && wire_types[0]==W_ERROR && wire_types[1]==W_DONE &&
           wire_u32(wire_payloads[0])==E_STATE && wire_u32(wire_payloads[1])==E_STATE;
    if(!ok) fprintf(stderr,"RED dispatch-schema2-unknown-no-notice rc=%d count=%u notice=%d quarantine=%d\n",
                    rc,wire_count,notice,input_is_quarantined(7));
    teardown(NULL);
    return ok?0:1;
}

static int dispatch_schema2_select_failed_key(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    dictionary_ops=g_ops; S->ui.output=worker_dispatch_output; S->ui.user=S;
    behavior=B_SELECT_BAD; peer=1; request_id=97; gui_role[0]=ROLE_NORMAL; wire_count=0;
    unsigned char payload[8]={0,0,0,2,0,0,0,1};
    wire_message request={W_QUERY_CURRENT_SPAN_CACHE,97,7,8,payload};
    int rc=dispatch(&request);
    int ok=rc==0 && !input_is_quarantined(7) && wire_count==2 &&
           wire_types[0]==W_ERROR && wire_types[1]==W_DONE &&
           wire_u32(wire_payloads[0])==E_STATE &&
           wire_u32(wire_payloads[1])==E_STATE;
    unsigned before=key_events; wire_count=0; request_id=98;
    unsigned char kp[12]={0,0,0,1,0,0,0,0,0,0,0,0};
    wire_message key={W_KEY,98,7,12,kp};
    rc=dispatch(&key);
    ok=ok && rc==0 && !input_is_quarantined(7) && key_events==before+1 &&
       wire_count>=1 && wire_types[wire_count-1]==W_DONE &&
       wire_u32(wire_payloads[wire_count-1])==0;
    if(!ok) fprintf(stderr,"RED dispatch-schema2-select-failed-key rc=%d events=%u quarantine=%d\n",
                    rc,key_events,input_is_quarantined(7));
    teardown(NULL);
    return ok?0:1;
}

static void teardown(host_correction_capture *c)
{
    if (c) host_correction_clear(c);
    host_span_link_invalidate(S);
    atok_adapter *a = &S->ui;
    /* The fixture hands malloc'd texts to the adapter, so the adapter frees
     * each one exactly once (including the ones clear_electronic() already
     * freed after an IMM_COMMIT callback).  Only the feedback array, which the
     * adapter never owns, stays in the fixture's owned list. */
    a->preedit_feedback = NULL;
    atok_adapter_destroy(a);
    for (unsigned i = 0; i < owned_count; i++) free(owned[i]);
    owned_count = 0;
}

static int selected_is(int provider)
{
    atok_adapter *a = &S->ui;
    return a->electronic_selected >= 0 && a->electronic_selected < a->electronic_count &&
           order[a->electronic_selected] == provider;
}
static int capture_ok(host_correction_capture *c)
{
    return host_correction_capture_begin(S, c) == 0 && c->active;
}

static int h_order(void)
{
    int ord[4] = {0, 1, 2, 3};
    setup(4, ord, 3);
    host_correction_capture c = {0};
    int ok = capture_ok(&c);
    worker_q26_tx_result r = {0};
    int rc = worker_dictionary_correction_transaction(S, &c, 0, &g_ops, &r);
    fprintf(stderr, "h-order rc=%d events=%u cleanup=%u outputs=%u entries=%u\n",
            rc, event_calls, cleanup_calls, output_events, r.entry_count);
    if (rc != WORKER_Q26_TX_OK) ok = 0;
    else {
        const char *ids[4] = {"span-only:0", "span-only:1", "span-only:2", "span-only:3"};
        const char *names[4] = {"D2", "D0", "D1", "D3"};
        const char *bodies[4] = {"B2", "B0", "B1", "B3"};
        ok = r.entry_count == 4 && !worker_dictionary_query_active() && output_events == 0;
        if (!ok) fprintf(stderr, "  fail: entry_count/scope/send\n");
        for (int i = 0; ok && i < 4; i++) {
            int one = !strcmp(r.entries[i].public_id, ids[i]) &&
                      text_matches(&r.entries[i].name, names[i]) &&
                      text_matches(&r.entries[i].body, bodies[i]) &&
                      r.entries[i].resource_count == 0 && !r.entries[i].resources;
            if (!one) fprintf(stderr, "  fail: entry %d id=%s name/body/resources\n", i, r.entries[i].public_id);
            ok = one;
        }
        ok = ok && text_matches(&r.title, "a") && selected_is(3) &&
             text_matches(&S->ui.electronic_body, "B3");
        if (!ok) fprintf(stderr, "  fail: title/selected/body\n");
        /* the transaction must not re-arm or consume the KEY grant the capture
         * already consumed, and must not move the grant's generation */
        int grant_ok = !S->ui.electronic_key_granted && !S->ui.electronic_key_active &&
                       S->ui.electronic_key_generation == c.key_generation &&
                       S->ui.electronic_key_selected == c.key_selected &&
                       !atok_adapter_current_span_cache_fresh(&S->ui, 0);
        if (!grant_ok) fprintf(stderr, "  fail: KEY grant state changed by the transaction\n");
        ok = ok && grant_ok;
        /* display order is D2,D0,D1,D3: every provider is selected, including
         * the original one as the last step, so the host-side restore is then
         * a pure no-op (no extra event). */
        ok = ok && event_calls == 4 && cleanup_calls == 4;
    }
    worker_dictionary_correction_result_free(&r);
    teardown(&c);
    if (!ok) fprintf(stderr, "RED h-order: first-span (no identity) transaction contract failed\n");
    return ok ? 0 : 1;
}

static int h_rotate_during_select(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    behavior=B_ROTATE_SLOT;
    host_correction_capture c={0};
    if(!capture_ok(&c))return 1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(S,&c,0,&g_ops,&r);
    int ok=rc==WORKER_Q26_TX_OK && r.entry_count==4 && selected_is(3);
    worker_dictionary_correction_result_free(&r);
    teardown(&c);
    if(!ok)fprintf(stderr,"RED h-rotate-during-select: path rotation prevented transaction\n");
    return ok?0:1;
}

static int h_rotate_prefix_republish(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    behavior=B_ROTATE_PREFIX;
    host_correction_capture c={0};
    if(!capture_ok(&c))return 1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(S,&c,0,&g_ops,&r);
    int ok=rc==WORKER_Q26_TX_OK && r.entry_count==4 && selected_is(3) &&
           text_matches(&S->ui.electronic_lookup_prefix,"a");
    worker_dictionary_correction_result_free(&r);
    teardown(&c);
    if(!ok)fprintf(stderr,"RED h-rotate-prefix-republish: rc=%d entries=%u selected=%d prefix_len=%zu events=%u cleanup=%u actions=%zu\n",
        rc,r.entry_count,selected_is(3),S->ui.electronic_lookup_prefix.length,event_calls,
        cleanup_calls,S->ui.window_action_count);
    return ok?0:1;
}

static int h_duplicate_path(void)
{
    int ord[4] = {0, 1, 3, 3};
    setup(4, ord, 3);
    host_correction_capture c = {0};
    int captured = capture_ok(&c);
    worker_q26_tx_result r = {0};
    int rc = captured
        ? worker_dictionary_correction_transaction(S, &c, 0, &g_ops, &r)
        : WORKER_Q26_TX_INTERNAL;
    int ok = captured && c.active && c.allowed_count == 3 &&
             rc == WORKER_Q26_TX_STALE && event_calls == 0 &&
             cleanup_calls == 0 && output_events == 0 &&
             !worker_dictionary_query_active() && !r.title.data &&
             !r.entry_count && !r.entries[0].body.data &&
             text_matches(&S->ui.preedit, "ab") && selected_is(3) &&
             text_matches(&S->ui.electronic_body, "B3") &&
             S->ui.electronic_metadata_revision == 10 &&
             S->ui.electronic_body_revision == 20;
    worker_dictionary_correction_result_free(&r);
    /* Fixture metadata borrows provider strings; avoid double-freeing the
     * deliberately duplicated slot when the adapter tears down. */
    S->ui.electronic_paths[3] = (atok_text){0};
    S->ui.electronic_names[3] = (atok_text){0};
    teardown(&c);
    if (!ok) fprintf(stderr, "RED h-duplicate-path: duplicate path was not deduplicated at capture then rejected stale before LE\n");
    return ok ? 0 : 1;
}

static int h_select_bad_body(void)
{
    int ord[4] = {0, 1, 2, 3};
    setup(4, ord, 3);
    behavior = B_SELECT_BAD;
    host_correction_capture c = {0};
    int ok = capture_ok(&c);
    worker_q26_tx_result r = {0};
    int rc = worker_dictionary_correction_transaction(S, &c, 0, &g_ops, &r);
    fprintf(stderr, "h-select-bad-body rc=%d events=%u entries=%u selected=%d body_empty=%d\n",
            rc, event_calls, r.entry_count, S->ui.electronic_selected,
            (int)S->ui.electronic_body.length);
    ok = ok && rc == WORKER_Q26_TX_SELECT_FAILED && r.entry_count == 0 &&
         !r.title.data && !r.entries[0].body.data && !worker_dictionary_query_active() &&
         event_calls == 2 && selected_is(3) && text_matches(&S->ui.electronic_body, "B3") &&
         text_matches(&S->ui.preedit, "ab");
    teardown(&c);
    if (!ok) fprintf(stderr, "RED h-select-bad-body: rejected select not restored or partially reported\n");
    return ok ? 0 : 1;
}

static int h_input_mutate(void)
{
    int ord[4] = {0, 1, 2, 3};
    setup(4, ord, 3);
    behavior = B_INPUT_MUTATE;
    host_correction_capture c = {0};
    int ok = capture_ok(&c);
    worker_q26_tx_result r = {0};
    int rc = worker_dictionary_correction_transaction(S, &c, 0, &g_ops, &r);
    fprintf(stderr, "h-input-mutate rc=%d events=%u entries=%u selected_provider=%d preedit0=%c\n",
            rc, event_calls, r.entry_count,
            S->ui.electronic_selected >= 0 ? order[S->ui.electronic_selected] : -1,
            S->ui.preedit.data ? (char)S->ui.preedit.data[0] : '?');
    ok = ok && rc == WORKER_Q26_TX_UNPROVEN && r.entry_count == 0 &&
         !worker_dictionary_query_active() && event_calls == 1;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED h-input-mutate: input-mutating select not classified SELECT_FAILED\n");
    return ok ? 0 : 1;
}

static int h_input_safe_restore_refused(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,2); /* selected provider is visited first; restore is then required */
    behavior=B_RESTORE_REFUSE;
    host_correction_capture c={0};
    int captured=capture_ok(&c);
    worker_q26_tx_result r={0};
    int rc=captured?worker_dictionary_correction_transaction(S,&c,0,&g_ops,&r):WORKER_Q26_TX_INTERNAL;
    int input_intact=text_matches(&S->ui.preedit,"ab")&&
        S->ui.preedit_feedback&&S->ui.preedit_feedback[0]==1&&S->ui.preedit_feedback[1]==2;
    int ok=captured&&rc!=WORKER_Q26_TX_OK&&r.entry_count==0&&input_intact&&
        event_calls==4&&S->ui.electronic_selected!=2&&!worker_dictionary_query_active();
    worker_dictionary_correction_result_free(&r);
    host_correction_abort_real(S,&c);
    dictionary_ops=g_ops;
    S->ui.output=worker_dispatch_output; S->ui.user=S;
    peer=1; request_id=95; gui_role[0]=ROLE_NORMAL; wire_count=0;
    unsigned char key_payload[12]={0,0,0,1,0,0,0,0,0,0,0,0};
    wire_message later_key={W_KEY,95,7,12,key_payload};
    unsigned before=key_events;
    assert(dispatch(&later_key)==0);
    ok=ok && key_events==before+1 && wire_count>=2 &&
       wire_types[wire_count-1]==W_DONE &&
       wire_u32(wire_payloads[wire_count-1])==0;
    teardown(&c);
    if(!ok)fprintf(stderr,"RED h-input-safe-restore-refused: restore-only refusal not safely rejected rc=%d\n",rc);
    else fprintf(stderr,"GREEN h-input-safe-restore-refused: restore refusal rejected with input intact\n");
    return ok?0:1;
}

static int h_output(int mode_commit)
{
    int ord[4] = {0, 1, 2, 3};
    setup(4, ord, 3);
    behavior = mode_commit ? B_OUTPUT_COMMIT : B_OUTPUT_RAW;
    commit_at_event = 2;
    host_correction_capture c = {0};
    int ok = capture_ok(&c);
    worker_q26_tx_result r = {0};
    int rc = worker_dictionary_correction_transaction(S, &c, 0, &g_ops, &r);
    fprintf(stderr, "h-output-%s rc=%d events=%u outputs=%d observed=%d entries=%u selected=%d sticky=%d\n",
            mode_commit ? "commit" : "raw", rc, event_calls, output_events, observed_output,
            r.entry_count, S->ui.electronic_selected, worker_dictionary_query_output_seen());
    ok = ok && rc == (mode_commit ? WORKER_Q26_TX_UNPROVEN : WORKER_Q26_TX_OUTPUT_SEEN) &&
         r.entry_count == 0 && !r.title.data &&
         !worker_dictionary_query_active() && observed_output >= 1 &&
         worker_dictionary_query_output_seen();
    /* display order visits D2 then D0 (commit) then D1, D3: the observed output
     * must stop further selects */
    if (mode_commit) ok = ok && event_calls == 2;
    else ok = ok && event_calls == 3 && selected_is(3) && text_matches(&S->ui.electronic_body, "B3");
    teardown(&c);
    if (!ok) fprintf(stderr, "RED h-output-%s: observed output not dropped/classified\n",
                     mode_commit ? "commit" : "raw");
    return ok ? 0 : 1;
}

static int h_output_input_mutate(void)
{
    int ord[4] = {0, 1, 2, 3};
    setup(4, ord, 3);
    behavior = B_OUTPUT_INPUT_MUTATE;
    host_correction_capture c = {0};
    int ok = capture_ok(&c);
    worker_q26_tx_result r = {0};
    int rc = worker_dictionary_correction_transaction(S, &c, 0, &g_ops, &r);
    ok = ok && rc == WORKER_Q26_TX_UNPROVEN && !r.entry_count &&
         !worker_dictionary_query_active() && observed_output >= 1 &&
         worker_dictionary_query_output_seen() && S->ui.preedit.data[0] == 'z';
    worker_dictionary_correction_result_free(&r);
    teardown(&c);
    if (!ok) fprintf(stderr, "RED h-output-input-mutate: sticky output masked an unproven input state rc=%d\n", rc);
    else fprintf(stderr, "GREEN h-output-input-mutate: unproven input dominates sticky output\n");
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "h-order";
    if (!strcmp(mode,"dispatch-schema2")) return dispatch_schema2();
    if (!strcmp(mode,"selfcheck-rawdic")) return selfcheck_rawdic();
    if (!strcmp(mode,"dispatch-schema2-input-drift")) return dispatch_schema2_input_drift();
    if (!strcmp(mode,"dispatch-schema2-unknown-no-notice")) return dispatch_schema2_unknown_no_notice();
    if (!strcmp(mode,"dispatch-schema2-select-failed-key")) return dispatch_schema2_select_failed_key();
    if (!strcmp(mode,"dispatch-schema2-resources")) return dispatch_schema2_resources();
    if (!strcmp(mode,"dispatch-schema2-publish-success")) return dispatch_schema2_publish_success();
    if (!strcmp(mode,"dispatch-schema2-publish-fail-after-114")) return dispatch_schema2_publish_fail_after_114();
    if (!strncmp(mode,"dispatch-schema2-publish-",25) &&
        strcmp(mode,"dispatch-schema2-publish-success") &&
        strcmp(mode,"dispatch-schema2-publish-fail-after-114") &&
        strcmp(mode,"dispatch-schema2-publish-empty-prefix"))
        return dispatch_schema2_publish_invalidate(mode);
    if (!strcmp(mode,"dispatch-schema2-publish-empty-prefix")) return dispatch_schema2_publish_empty_prefix();
    if (!strcmp(mode,"dispatch-schema2-audio-fail")) return dispatch_schema2_audio_fail();
    if (!strcmp(mode,"dispatch-schema2-audio-partial")) return dispatch_schema2_audio_partial();
    if (!strcmp(mode,"dispatch-schema2-audio-same-key")) return dispatch_schema2_audio_same_key();
    if (!strcmp(mode,"dispatch-schema2-images-eight")) return dispatch_schema2_images_eight();
    if (!strcmp(mode,"dispatch-schema2-image-sound-real-image")) return dispatch_schema2_image_sound_real_image(0);
    if (!strcmp(mode,"dispatch-schema2-image-sound-real-image-limit-split")) return dispatch_schema2_image_sound_real_image(1);
    if (!strcmp(mode,"dispatch-schema2-entry-budgets")) return dispatch_schema2_entry_local_budgets();
    if (!strcmp(mode,"dispatch-schema2-base-missing")) return dispatch_schema2_base_missing();
    if (!strcmp(mode,"dispatch-schema2-shared-budget")) return dispatch_schema2_shared_budget();
    if (!strcmp(mode,"dispatch-schema2-resource-input-drift")) return dispatch_schema2_input_drift_during_resources();
    if (!strcmp(mode,"dispatch-schema2-resource-output")) return dispatch_schema2_output_during_resources();
    if (!strcmp(mode,"dispatch-schema2-images-limit-split")) return dispatch_schema2_images_limit_split();
    if (!strcmp(mode,"dispatch-schema2-image-format-zero")) return dispatch_schema2_invalid_image(IMAGE_FORMAT_ZERO,mode);
    if (!strcmp(mode,"dispatch-schema2-image-empty")) return dispatch_schema2_invalid_image(IMAGE_EMPTY,mode);
    if (!strcmp(mode,"dispatch-schema2-image-audio-format")) return dispatch_schema2_invalid_image(IMAGE_AUDIO,mode);
    if (!strcmp(mode,"dispatch-schema2-image-sound-collision")) return dispatch_schema2_image_sound_key_collision();
    if (!strcmp(mode,"renderer-regressions")) return schema2_renderer_regressions();
    if (!strcmp(mode,"render-over-8m")) return render_over_8m();
    if (!strcmp(mode,"send-audio-declaration-mismatch")) return send_audio_declaration_mismatch();
    if (!strcmp(mode,"send-audio-over-8m")) return send_audio_over_8m();
    if (!strcmp(mode, "h-order")) return h_order();
    if (!strcmp(mode, "h-duplicate-path")) return h_duplicate_path();
    if (!strcmp(mode, "h-rotate-during-select")) return h_rotate_during_select();
    if (!strcmp(mode, "h-rotate-prefix-republish")) return h_rotate_prefix_republish();
    if (!strcmp(mode, "h-select-bad-body")) return h_select_bad_body();
    if (!strcmp(mode, "h-input-mutate")) return h_input_mutate();
    if (!strcmp(mode, "h-input-safe-restore-refused")) return h_input_safe_restore_refused();
    if (!strcmp(mode, "h-output-raw")) return h_output(0);
    if (!strcmp(mode, "h-output-commit")) return h_output(1);
    if (!strcmp(mode, "h-output-input-mutate")) return h_output_input_mutate();
    fprintf(stderr, "unknown mode %s\n", mode);
    return 2;
}
