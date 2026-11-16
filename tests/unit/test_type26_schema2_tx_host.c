/* Integration probe for the opt-in schema-2 dispatch: real worker dispatch,
 * real le_host.c capture/select/restore/verify and adapter, with a synthetic LE
 * if_SendEvent.  The dispatch test seam replaces only dictionary I/O/profile
 * operations; it still traverses the production request, response, snapshot,
 * error, quarantine, and DONE paths.
 *
 * No product LE, no store, no GUI, no real home.
 *
 * Build (container):
 *   gcc -std=c11 -Wall -Wextra -Werror -UNDEBUG -DWORKER_DICTIONARY_TESTING \
 *     -I/repo/src/worker -I/repo/src/host -I/repo/src/ipc -I$IIIMF/include \
 *     -c probe_real_host.c /repo/src/worker/worker_dictionary.c \
 *     /repo/src/host/atok_adapter.c /repo/src/ipc/wire.c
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
 */
#define _GNU_SOURCE
#include "le_host.c"
#define main worker_process_entry
#define output worker_dispatch_output
#include "../../src/worker/main.c"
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
#include "worker_dictionary.h"
#include "native_store.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
static unsigned event_calls, cleanup_calls, output_events, prepare_events;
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

enum behavior { B_NORMAL, B_SELECT_BAD, B_INPUT_MUTATE, B_OUTPUT_RAW, B_OUTPUT_COMMIT, B_RESTORE_REFUSE, B_OUTPUT_INPUT_MUTATE, B_ROTATE_SLOT, B_ROTATE_PREFIX };
static enum behavior behavior;
static unsigned commit_at_event = 1;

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
        ++prepare_events;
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
static int op_send_audio(uint32_t s, const char *d, uint32_t k, uint32_t f,
                         const unsigned char *p, size_t n)
{(void)s; (void)d; (void)k; (void)f; (void)p; (void)n; return 0; }
static void op_send_message(uint32_t t, uint32_t s, const void *p, uint32_t n)
{(void)t; (void)s; (void)p; (void)n; ++output_events; }
static int op_ordinary_session(uint32_t id) { return id == S->id; }
static uint32_t wire_types[16], wire_sessions[16], wire_requests[16];
static unsigned wire_count;
static unsigned char wire_payloads[16][65536];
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
    wire_types[wire_count]=type; wire_requests[wire_count]=req;
    wire_sessions[wire_count]=sid; wire_lengths[wire_count]=n;
    if (n) memcpy(wire_payloads[wire_count],data,n);
    ++wire_count;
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
    g_ops.utf8_from_units = op_utf8;
    event_calls = cleanup_calls = output_events = prepare_events =
        observed_output = key_events = 0;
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
        snprintf(buf, sizeof buf, "B%d", i); prov_body[i] = ascii_text(buf);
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
static void teardown(host_correction_capture *c);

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

static int h_empty_prefix(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    S->ui.electronic_heading.length=1;
    free(S->ui.electronic_lookup_prefix.data);
    S->ui.electronic_lookup_prefix.data=NULL;
    S->ui.electronic_lookup_prefix.length=0;
    host_correction_capture c={0};
    int captured=capture_ok(&c);
    worker_q26_tx_result r={0};
    int rc=captured?worker_dictionary_correction_transaction(S,&c,0,&g_ops,&r):
                    WORKER_Q26_TX_INTERNAL;
    int ok=captured&&rc==WORKER_Q26_TX_OK&&r.entry_count==4&&selected_is(3)&&
           text_matches(&r.title,"a")&&text_matches(&S->ui.electronic_heading,"a")&&
           S->ui.electronic_lookup_prefix.length==0&&!output_events&&event_calls==4&&
            cleanup_calls==4&&!prepare_events&&!worker_dictionary_query_active();
    ok=ok&&!S->ui.electronic_key_granted&&!S->ui.electronic_key_active&&
        S->ui.electronic_key_generation==c.key_generation&&
        S->ui.electronic_key_selected==c.key_selected&&
        !atok_adapter_current_span_cache_fresh(&S->ui,0);
    const int expected[4]={2,0,1,3};
    for(int i=0;ok&&i<4;i++) {
        char body[8],name[8];
        snprintf(body,sizeof body,"B%d",expected[i]);
        snprintf(name,sizeof name,"D%d",expected[i]);
        char id[32];
        snprintf(id,sizeof id,"span-only:%d",i);
        ok=!strcmp(r.entries[i].public_id,id)&&
           text_matches(&r.entries[i].body,body)&&text_matches(&r.entries[i].name,name);
    }
    worker_dictionary_correction_result_free(&r);
    teardown(&c);
    if(!ok)fprintf(stderr,"RED h-empty-prefix: multi-provider transaction failed\n");
    return ok?0:1;
}

static int h_empty_prefix_drift(int input_change)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    S->ui.electronic_heading.length=1;
    free(S->ui.electronic_lookup_prefix.data);
    S->ui.electronic_lookup_prefix.data=NULL;
    S->ui.electronic_lookup_prefix.length=0;
    host_correction_capture c={0};
    int captured=capture_ok(&c);
    if(captured) {
        if(input_change) S->ui.preedit.data[0]='z';
        else {
            S->ui.electronic_lookup_prefix.data=make_text("a");
            S->ui.electronic_lookup_prefix.length=1;
        }
    }
    worker_q26_tx_result r={0};
    int rc=captured?worker_dictionary_correction_transaction(S,&c,0,&g_ops,&r):
                    WORKER_Q26_TX_INTERNAL;
    int expected=input_change?WORKER_Q26_TX_UNPROVEN:WORKER_Q26_TX_DETAIL_ONLY;
    int ok=captured&&rc==expected&&!r.entry_count&&
           (input_change?event_calls==0:(event_calls==4&&cleanup_calls==4&&selected_is(3)))&&
           prepare_events==0&&
           !worker_dictionary_query_active();
    worker_dictionary_correction_result_free(&r);
    teardown(&c);
    const char *mode=input_change?"h-empty-prefix-input-change":
                                  "h-empty-prefix-becomes-nonempty";
    if(!ok)fprintf(stderr,"RED %s: drift was not safely rejected rc=%d\n",mode,rc);
    return ok?0:1;
}

static int h_empty_prefix_output_sticky(void)
{
    int ord[4]={0,1,2,3};
    setup(4,ord,3);
    S->ui.electronic_heading.length=1;
    free(S->ui.electronic_lookup_prefix.data);
    S->ui.electronic_lookup_prefix.data=NULL;
    S->ui.electronic_lookup_prefix.length=0;
    behavior=B_OUTPUT_RAW;
    commit_at_event=1;
    host_correction_capture c={0};
    int captured=capture_ok(&c);
    worker_q26_tx_result r={0};
    int rc=captured?worker_dictionary_correction_transaction(S,&c,0,&g_ops,&r):
                    WORKER_Q26_TX_INTERNAL;
    int ok=captured&&rc==WORKER_Q26_TX_OUTPUT_SEEN&&
           !r.entry_count&&!r.title.data&&output_events>0&&
           worker_dictionary_query_output_seen()&&event_calls==2&&
           !prepare_events&&!worker_dictionary_query_active();
    ok=ok&&!S->ui.electronic_key_granted&&!S->ui.electronic_key_active&&
       S->ui.electronic_key_generation==c.key_generation&&
       S->ui.electronic_key_selected==c.key_selected&&
       !atok_adapter_current_span_cache_fresh(&S->ui,0);
    worker_dictionary_correction_result_free(&r);
    teardown(&c);
    if(!ok)fprintf(stderr,
       "RED h-empty-prefix-output-sticky rc=%d events=%u prep=%u output=%u sticky=%d entries=%u\n",
       rc,event_calls,prepare_events,output_events,worker_dictionary_query_output_seen(),
       r.entry_count);
    else fprintf(stderr,"GREEN h-empty-prefix-output-sticky: result suppressed; grant one-shot\n");
    return ok?0:1;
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
    host_correction_abort(S,&c);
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
    if (!strcmp(mode,"dispatch-schema2-input-drift")) return dispatch_schema2_input_drift();
    if (!strcmp(mode,"dispatch-schema2-unknown-no-notice")) return dispatch_schema2_unknown_no_notice();
    if (!strcmp(mode,"dispatch-schema2-select-failed-key")) return dispatch_schema2_select_failed_key();
    if (!strcmp(mode, "h-order")) return h_order();
    if (!strcmp(mode, "h-empty-prefix")) return h_empty_prefix();
    if (!strcmp(mode, "h-empty-prefix-output-sticky")) return h_empty_prefix_output_sticky();
    if (!strcmp(mode, "h-empty-prefix-becomes-nonempty"))
        return h_empty_prefix_drift(0);
    if (!strcmp(mode, "h-empty-prefix-input-change"))
        return h_empty_prefix_drift(1);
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
