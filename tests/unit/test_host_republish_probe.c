/* Independent host-level probe for the uncommitted
 * host_correction_republish() + path-rotation changes.
 *
 * This file deliberately does NOT reuse tests/unit/test_type26_schema2_tx*.c.
 * It includes the real src/host/le_host.c and links the real atok_adapter.c,
 * then drives capture/select/restore/republish with a synthetic LE.
 *
 * Build (container, repo read-only):
 *   gcc -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG -g \
 *     -I/ext/trunk/include -Isrc/host -Isrc/ipc \
 *     /acceptance/host_republish_probe.c src/host/atok_adapter.c \
 *     src/host/electronic_title.c src/ipc/aux_wire.c \
 *     src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
 *     src/ipc/kana_baseline.c -ldl -o probe
 */
#define _GNU_SOURCE
#include "le_host.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

iml_methods_t _iml_methods;
iml_methods_wrapper_t _iml_methods_wrapper;
void *host_file_function(const char *name) { (void)name; return NULL; }
int host_readonly_begin(uint32_t command) { (void)command; return 0; }
int host_readonly_end(void) { return 0; }

static host_session *S;
static if_methods_t fake_methods;
static unsigned events, deletes, output_calls;
static unsigned prepare_seen, prepare_bad;
static unsigned scope_seen, path_seen;
static unsigned select_seen;
static const UTFCHAR *expect_select_path;

enum prep_behavior { P_OK, P_EMPTY, P_BODY, P_NOREP, P_PREEDIT, P_OVERFLOW };
static enum prep_behavior prep_behavior;

static void *fixture_owned[4096];
static size_t fixture_owned_count;
static atok_text T(const char *s)
{
    size_t n = strlen(s);
    UTFCHAR *p = calloc(n + 1, sizeof(*p));
    assert(p);
    for (size_t i = 0; i < n; ++i) p[i] = (UTFCHAR)(unsigned char)s[i];
    assert(fixture_owned_count < sizeof fixture_owned / sizeof fixture_owned[0]);
    fixture_owned[fixture_owned_count++] = p;
    return (atok_text){p, n};
}
static void free_fixture(void *p)
{
    for (size_t i = 0; i < fixture_owned_count; ++i)
        if (fixture_owned[i] == p) {
            fixture_owned[i] = fixture_owned[--fixture_owned_count];
            free(p);
            return;
        }
    assert(!"fixture pointer not tracked");
}
static int eq(const atok_text *t, const char *s)
{
    size_t n = strlen(s);
    if (!t || !t->data || t->length != n) return 0;
    for (size_t i = 0; i < n; ++i)
        if (t->data[i] != (UTFCHAR)(unsigned char)s[i]) return 0;
    return 1;
}
static void probe_output(void *user, atok_output_kind kind, const void *data)
{
    (void)user; (void)kind; (void)data; ++output_calls;
}

static int raw[3] = {1, 1, 1};
static int order[3] = {0, 1, 2};
static atok_text paths[3], names[3], bodies[3];

static void install_slots(void)
{
    atok_adapter *a = &S->ui;
    for (int slot = 0; slot < 3; ++slot) {
        int prov = order[slot];
        a->electronic_paths[slot] = paths[prov];
        a->electronic_names[slot] = names[prov];
        a->electronic_raw_enabled[slot] = raw[prov];
    }
    a->electronic_count = 3;
}

static void emit_action(void)
{
    int ints[] = {4, 0, (int)0x8c100001u, 0};
    IMAuxDrawCallbackStruct draw = {"jp.co.justsystem.atokx3.BasicAux", 1, 4, ints, 0, NULL};
    assert(atok_adapter_instruction(&S->ui, IMM_AUX_DRAW_2, &draw) == 1);
}

static void fake_send_event(iml_session session, IMInputEvent *event)
{
    assert(session == &S->le);
    ++events;
    assert(event && event->type == IM_EventAuxSet);
    IMAuxDrawCallbackStruct *aux = event->aux.aux;
    assert(aux && aux->aux_name &&
           !strcmp(aux->aux_name, "jp.co.justsystem.atokx3.BasicAux"));
    assert(aux->aux_index == 1 && aux->count_integer_values == 6 &&
           aux->count_string_values == 0);
    const int *v = aux->integer_values;
    assert(v[0] == 6 && v[1] == 0 && (uint32_t)v[2] == 0x81001001u &&
           v[3] != 0 && v[4] == 17 && v[5] == 0);
    ++prepare_seen;
    /* The worker must publish both scopes around this call and must pass the
     * ORIGINAL captured path (not the currently selected provider). */
    if (current_span_scope_id != 7 || current_span_resource_scope_id != 7)
        ++scope_seen;
    if (!current_span_resource_path ||
        current_span_resource_path_length != S->ui.electronic_paths[0].length ||
        memcmp(current_span_resource_path, S->ui.electronic_paths[0].data,
               current_span_resource_path_length * sizeof(UTFCHAR)))
        ++path_seen;

    if (prep_behavior == P_OK || prep_behavior == P_OVERFLOW) {
        S->ui.electronic_lookup_prefix = T("a");
        S->ui.electronic_heading = T("ax");
        S->ui.electronic_body = bodies[0];
        ++S->ui.electronic_metadata_revision;
        ++S->ui.electronic_body_revision;
        if (prep_behavior == P_OVERFLOW) {
            S->ui.window_action_overflow = 1;
        } else {
            emit_action();
        }
    } else if (prep_behavior == P_EMPTY) {
        S->ui.electronic_lookup_prefix.length = 0;
        ++S->ui.electronic_metadata_revision;
        ++S->ui.electronic_body_revision;
        emit_action();
    } else if (prep_behavior == P_BODY) {
        S->ui.electronic_lookup_prefix = T("a");
        S->ui.electronic_body = T("BX");
        ++S->ui.electronic_metadata_revision;
        ++S->ui.electronic_body_revision;
        emit_action();
    } else if (prep_behavior == P_PREEDIT) {
        S->ui.electronic_lookup_prefix = T("a");
        S->ui.preedit.data[0] = 'z';
        ++S->ui.electronic_metadata_revision;
        ++S->ui.electronic_body_revision;
        emit_action();
    } else if (prep_behavior == P_NOREP) {
        /* Keep later checks valid so this case isolates revision validation. */
        S->ui.electronic_lookup_prefix = T("a");
        emit_action();
    }
}

static void *fake_delete(iml_session session)
{
    (void)session; ++deletes; return NULL;
}

/* Fake LE select: resolve the requested path, swap it to slot 0 (LE keeps the
 * selected index at 0 and rotates paths/raw bits), and clear lookup_prefix on
 * every body notification, like the real LE. */
static void fake_select_event(iml_session session, IMInputEvent *event)
{
    assert(session == &S->le);
    ++events; ++select_seen;
    assert(event && event->type == IM_EventAux);
    IMAuxDrawCallbackStruct *aux = event->aux.aux;
    assert(aux && aux->count_integer_values == 5 && aux->count_string_values == 1);
    const int *v = aux->integer_values;
    assert(v[0] == 5 && v[1] == 1 && (uint32_t)v[2] == 0x8c000002u && v[3] != 0);
    IMText *p = &aux->string_values[0];
    if (expect_select_path)
        assert(p->encoding == UTF16_CODESET &&
               p->char_length == (unsigned)S->ui.electronic_paths[v[4]].length &&
               !memcmp(p->text.utf_chars, S->ui.electronic_paths[v[4]].data,
                       S->ui.electronic_paths[v[4]].length * sizeof(UTFCHAR)));
    int target = v[4];
    int prov = order[target];
    int tmp = order[0]; order[0] = order[target]; order[target] = tmp;
    install_slots();
    S->ui.electronic_selected = 0;
    S->ui.electronic_body = bodies[prov];
    S->ui.electronic_lookup_prefix.length = 0;   /* real LE: s2=0 */
    ++S->ui.electronic_metadata_revision;
    ++S->ui.electronic_body_revision;
}

static void fake_send(iml_session session, IMInputEvent *event)
{
    if (event && event->type == IM_EventAux &&
        (uint32_t)event->aux.aux->integer_values[2] == 0x8c000002u) {
        fake_select_event(session, event);
        return;
    }
    fake_send_event(session, event);
}

static void setup(void)
{
    memset(&sessions[0], 0, sizeof sessions[0]);
    S = &sessions[0];
    S->id = 7;
    atok_adapter_init(&S->ui, probe_output, &S->ui);
    paths[0] = T("/D0"); paths[1] = T("/D1"); paths[2] = T("/D2");
    names[0] = T("N0"); names[1] = T("N1"); names[2] = T("N2");
    bodies[0] = T("B0"); bodies[1] = T("B1"); bodies[2] = T("B2");
    raw[0] = raw[1] = raw[2] = 1;
    order[0] = 0; order[1] = 1; order[2] = 2;
    atok_adapter *a = &S->ui;
    a->focused = 1; a->caret = 1;
    a->preedit = T("ab");
    a->preedit_feedback = calloc(2, sizeof(uint32_t));
    a->preedit_feedback[0] = 1; a->preedit_feedback[1] = 2;
    a->electronic_heading = T("ax");
    a->electronic_body = T("B0");
    a->electronic_lookup_prefix = T("a");
    a->electronic_metadata_revision = 10;
    a->electronic_body_revision = 20;
    a->electronic_key_generation = 5;
    a->electronic_key_selected = 0;
    a->electronic_key_granted = 1;
    a->electronic_key_granted_generation = 5;
    a->electronic_key_metadata_revision = 10;
    a->electronic_key_body_revision = 20;
    a->electronic_selected = 0;
    install_slots();
    fake_methods = (if_methods_t){0};
    fake_methods.if_SendEvent = fake_send;
    methods = &fake_methods;
    callbacks.iml_delete = fake_delete;
    events = deletes = output_calls = 0;
    prepare_seen = prepare_bad = scope_seen = path_seen = 0;
    select_seen = 0;
    expect_select_path = NULL;
    prep_behavior = P_OK;
}

static void publish_scopes(void)
{
    host_current_span_scope(S->id, 1);
    IMText p = {.encoding = UTF16_CODESET, .char_length = (int)paths[0].length};
    p.text.utf_chars = paths[0].data;
    host_current_span_resource_scope(S->id, &p, 1);
}
static void clear_scopes(void)
{
    host_current_span_resource_scope(S->id, NULL, 0);
    host_current_span_scope(S->id, 0);
}

static int capture_ok(host_correction_capture *c)
{
    int rc = host_correction_capture_begin(S, c);
    if (rc != 0 || !c->active || c->allowed_count != 3 ||
        !eq(&c->original_prefix, "a") || !eq(&c->original_body, "B0")) {
        fprintf(stderr,
            "capfail rc=%d active=%d allowed=%d focus=%d vis=%d pre=%zu fb=%p caret=%d "
            "prefix=%zu/%p count=%d sel=%d raw=%d fresh=%d gen=%llu/%llu md=%u/%u bd=%u/%u ksel=%d\n",
            rc,c->active,c->allowed_count,S->ui.focused,S->ui.visible,
            S->ui.preedit.length,(void*)S->ui.preedit_feedback,S->ui.caret,
            S->ui.electronic_lookup_prefix.length,(void*)S->ui.electronic_lookup_prefix.data,
            S->ui.electronic_count,S->ui.electronic_selected,
            S->ui.electronic_raw_enabled[S->ui.electronic_selected],
            atok_adapter_current_span_cache_fresh(&S->ui,0),
            (unsigned long long)S->ui.electronic_key_granted_generation,
            (unsigned long long)S->ui.electronic_key_generation,
            S->ui.electronic_key_metadata_revision,S->ui.electronic_metadata_revision,
            S->ui.electronic_key_body_revision,S->ui.electronic_body_revision,
            S->ui.electronic_key_selected);
        return 10;
    }
    return 1;
}

/* Select provider 1 (LE rotates), restore, then republish. */
static int lost_prefix_flow(host_correction_capture *c)
{
    IMText p = {.encoding = UTF16_CODESET, .char_length = (int)paths[1].length};
    p.text.utf_chars = paths[1].data;
    expect_select_path = paths[1].data;
    if (host_correction_select(S, c, 101, &p) != 0) return 1;
    if (!eq(&S->ui.electronic_lookup_prefix, "")) return 2;
    expect_select_path = NULL;
    if (host_correction_restore(S, c, 102) != 0) return 3;
    if (!eq(&S->ui.electronic_paths[0], "/D0")) return 4;
    if (!eq(&S->ui.electronic_lookup_prefix, "")) return 5;
    return 0;
}

static int t_happy(void)
{
    setup();
    host_correction_capture c = {0};
    if (!capture_ok(&c)) return 10;
    if (lost_prefix_flow(&c)) return 11;
    size_t mark = atok_adapter_window_action_count(&S->ui);
    publish_scopes();
    prep_behavior = P_OK;
    int rc = host_correction_republish(S, &c, 0, 201);
    clear_scopes();
    int ok = rc == 0 && prepare_seen == 1 && scope_seen == 0 && path_seen == 0 &&
             output_calls == 0 &&
             eq(&S->ui.electronic_lookup_prefix, "a") &&
             eq(&S->ui.electronic_body, "B0") &&
             atok_adapter_window_action_count(&S->ui) == mark &&
             host_correction_verify(S, &c, 0) == HOST_CORRECTION_EXACT;
    host_correction_clear(&c);
    if (!ok)fprintf(stderr,
        "RED happy rc=%d prep=%u scope=%u path=%u out=%u prefix=%zu body=%zu actions=%zu\n",
        rc,prepare_seen,scope_seen,path_seen,output_calls,
        S->ui.electronic_lookup_prefix.length,S->ui.electronic_body.length,
        atok_adapter_window_action_count(&S->ui));
    return ok ? 0 : 1;
}

static int t_prior_action_preserved(void)
{
    setup();
    host_correction_capture c = {0};
    if (!capture_ok(&c)) return 10;
    if (lost_prefix_flow(&c)) return 11;
    /* An unrelated pending action from an earlier window update. */
    atok_adapter_window_actions_begin(&S->ui, 1);
    emit_action();
    int before = (int)atok_adapter_window_action_count(&S->ui);
    publish_scopes();
    prep_behavior = P_OK;
    int rc = host_correction_republish(S, &c, 0, 301);
    clear_scopes();
    int ok = rc == 0 && before == 1 &&
             (int)atok_adapter_window_action_count(&S->ui) == 1 &&
             atok_adapter_window_action_at(&S->ui, 0) &&
             atok_adapter_window_action_at(&S->ui, 0)->origin == 1;
    host_correction_clear(&c);
    if (!ok)fprintf(stderr,"RED prior-action rc=%d before=%d after=%zu\n",rc,before,
                    atok_adapter_window_action_count(&S->ui));
    return ok ? 0 : 1;
}

#define FAIL_CASE(name, behavior_code, want_events) \
static int name(void) { \
    setup(); \
    host_correction_capture c = {0}; \
    if (!capture_ok(&c)) return 10; \
    if (lost_prefix_flow(&c)) return 11; \
    size_t mark = atok_adapter_window_action_count(&S->ui); \
    publish_scopes(); \
    prep_behavior = behavior_code; \
    int rc = host_correction_republish(S, &c, 0, 401); \
    clear_scopes(); \
    int ok = rc == -1 && output_calls == 0 && \
             prepare_seen == 1 && atok_adapter_window_action_count(&S->ui) == mark; \
    host_correction_clear(&c); \
    if (!ok)fprintf(stderr,"RED " #name " rc=%d prep=%u out=%u actions=%zu/%zu prefix=%zu\\n", \
        rc,prepare_seen,output_calls, \
        atok_adapter_window_action_count(&S->ui),mark,S->ui.electronic_lookup_prefix.length); \
    return ok ? 0 : 1; \
}

FAIL_CASE(t_no_revision, P_NOREP, 1)
FAIL_CASE(t_body_mismatch, P_BODY, 1)
FAIL_CASE(t_prefix_empty, P_EMPTY, 1)
FAIL_CASE(t_preedit_mutate, P_PREEDIT, 1)
FAIL_CASE(t_action_overflow, P_OVERFLOW, 1)

static int t_capture_one_shot(void)
{
    setup();
    host_correction_capture c = {0};
    if (!capture_ok(&c)) return 10;
    host_correction_capture c2 = {0};
    int second = host_correction_capture_begin(S, &c2);
    host_correction_clear(&c);
    if (second != -1)fprintf(stderr,"RED one-shot second capture rc=%d\n",second);
    return second == -1 ? 0 : 1;
}

static int t_republish_rejects_mismatched_capture(void)
{
    setup();
    host_correction_capture c = {0};
    if (!capture_ok(&c)) return 10;
    if (lost_prefix_flow(&c)) return 11;
    publish_scopes();
    prep_behavior = P_OK;
    c.session_id = 99;                 /* not this session */
    int rc = host_correction_republish(S, &c, 0, 501);
    clear_scopes();
    int ok = rc == -1 && prepare_seen == 0;
    host_correction_clear(&c);
    if (!ok)fprintf(stderr,"RED session mismatch rc=%d prep=%u\n",rc,prepare_seen);
    return ok ? 0 : 1;
}

static int t_empty_original_must_not_republish(void)
{
    setup();
    host_correction_capture c={0};
    if(!capture_ok(&c))return 10;
    if(lost_prefix_flow(&c))return 11;
    free(c.original_prefix.data);
    c.original_prefix=(atok_text){0};
    publish_scopes();
    prep_behavior=P_OK;
    int rc=host_correction_republish(S,&c,0,700);
    clear_scopes();
    int ok=rc==-1&&prepare_seen==0;
    host_correction_clear(&c);
    if(!ok)fprintf(stderr,"RED empty original prefix rc=%d prep=%u\n",rc,prepare_seen);
    return ok?0:1;
}

static int t_empty_to_nonempty_must_not_prepare(void)
{
    setup();
    free_fixture(S->ui.electronic_lookup_prefix.data);
    S->ui.electronic_lookup_prefix=(atok_text){0};
    S->ui.electronic_heading=T("a");
    host_correction_capture c={0};
    int captured=host_correction_capture_begin(S,&c);
    if(captured!=0||!c.active||c.original_prefix.length!=0) {
        host_correction_clear(&c);
        fprintf(stderr,"RED empty-to-nonempty capture rc=%d active=%d prefix=%zu\n",
                captured,c.active,c.original_prefix.length);
        return 1;
    }
    /* Model a later LE notification without a new KEY grant. Advance both
     * revisions so this case reaches the original-prefix host guard rather
     * than being rejected by the revision freshness check. */
    S->ui.electronic_lookup_prefix=T("a");
    ++S->ui.electronic_metadata_revision;
    ++S->ui.electronic_body_revision;
    publish_scopes();
    prep_behavior=P_OK;
    size_t mark=atok_adapter_window_action_count(&S->ui);
    int rc=host_correction_republish(S,&c,0,701);
    clear_scopes();
    int classification=host_correction_verify(S,&c,0);
    int revisions_advanced=S->ui.electronic_metadata_revision!=c.metadata_revision&&
                           S->ui.electronic_body_revision!=c.body_revision;
    int ok=revisions_advanced&&rc==-1&&prepare_seen==0&&output_calls==0&&
           atok_adapter_window_action_count(&S->ui)==mark&&
           classification==HOST_CORRECTION_DETAIL_ONLY;
    host_correction_clear(&c);
    if(!ok)fprintf(stderr,
        "RED empty-to-nonempty rc=%d prep=%u output=%u actions=%zu/%zu verify=%d revisions_advanced=%d\n",
        rc,prepare_seen,output_calls,atok_adapter_window_action_count(&S->ui),mark,
        classification,revisions_advanced);
    return ok?0:1;
}

static int t_requires_scope(void)
{
    setup();
    host_correction_capture c = {0};
    if (!capture_ok(&c)) return 10;
    if (lost_prefix_flow(&c)) return 11;
    prep_behavior = P_OK;
    /* No current-span scope: the fixed prepare must refuse before send. */
    int rc = host_correction_republish(S, &c, 0, 701);
    int ok = rc == -1 && prepare_seen == 0;
    host_correction_clear(&c);
    if (!ok)fprintf(stderr,"RED requires-scope rc=%d prep=%u\n",rc,prepare_seen);
    return ok ? 0 : 1;
}

static int t_requires_current_span_scope(void)
{
    setup();
    host_correction_capture c = {0};
    if (!capture_ok(&c)) return 10;
    if (lost_prefix_flow(&c)) return 11;
    /* Publish only the resource scope; current-span scope is absent. */
    IMText p = {.encoding = UTF16_CODESET, .char_length = (int)paths[0].length};
    p.text.utf_chars = paths[0].data;
    host_current_span_resource_scope(S->id, &p, 1);
    int rc = host_correction_republish(S, &c, 0, 702);
    clear_scopes();
    int ok = rc == -1 && prepare_seen == 0;
    host_correction_clear(&c);
    if (!ok) fprintf(stderr,"RED republish-requires-current-span-scope rc=%d prep=%u\n",
                     rc,prepare_seen);
    return ok ? 0 : 1;
}

static int t_requires_resource_scope(void)
{
    setup();
    host_correction_capture c = {0};
    if (!capture_ok(&c)) return 10;
    if (lost_prefix_flow(&c)) return 11;
    /* Publish only the current-span scope; resource scope is absent. */
    host_current_span_scope(S->id, 1);
    int rc = host_correction_republish(S, &c, 0, 703);
    clear_scopes();
    int ok = rc == -1 && prepare_seen == 0;
    host_correction_clear(&c);
    if (!ok) fprintf(stderr,"RED republish-requires-resource-scope rc=%d prep=%u\n",
                     rc,prepare_seen);
    return ok ? 0 : 1;
}

static int t_rotation_select_restore(void)
{
    setup();
    host_correction_capture c = {0};
    if (!capture_ok(&c)) return 10;
    /* Select D1: LE rotates paths/raw while selected stays 0. */
    IMText p = {.encoding = UTF16_CODESET, .char_length = (int)paths[1].length};
    p.text.utf_chars = paths[1].data;
    expect_select_path = paths[1].data;
    int sr = host_correction_select(S, &c, 601, &p);
    int ok1 = sr == 0 && eq(&S->ui.electronic_paths[0], "/D1") &&
              S->ui.electronic_raw_enabled[0] == 1 &&
              eq(&S->ui.electronic_body, "B1") &&
              eq(&S->ui.electronic_lookup_prefix, "");
    /* After rotation, raw[(index of D0)] must still identify D0. */
    int d0 = -1;
    for (int i = 0; i < 3; ++i) if (eq(&S->ui.electronic_paths[i], "/D0")) d0 = i;
    int ok2 = d0 >= 0 && S->ui.electronic_raw_enabled[d0] == 1;
    int rr = host_correction_restore(S, &c, 602);
    int ok3 = rr == 0 && eq(&S->ui.electronic_paths[0], "/D0") &&
              eq(&S->ui.electronic_body, "B0") &&
              eq(&S->ui.electronic_lookup_prefix, "");
    host_correction_clear(&c);
    if (!(ok1 && ok2 && ok3))
        fprintf(stderr,"RED rotation sr=%d rr=%d ok=%d/%d/%d d0=%d\n",sr,rr,ok1,ok2,ok3,d0);
    return (ok1 && ok2 && ok3) ? 0 : 1;
}

static void teardown(void)
{
    atok_adapter *a = &S->ui;
    void *adapter_owned[5 + 20 + ATOK_WINDOW_ACTION_MAX];
    size_t n = 0;
    adapter_owned[n++] = a->preedit_feedback;
    adapter_owned[n++] = a->preedit.data;
    adapter_owned[n++] = a->electronic_heading.data;
    adapter_owned[n++] = a->electronic_body.data;
    adapter_owned[n++] = a->electronic_lookup_prefix.data;
    for (int i = 0; i < 10 && i < a->electronic_count; ++i) {
        adapter_owned[n++] = a->electronic_paths[i].data;
        adapter_owned[n++] = a->electronic_names[i].data;
    }
    for (size_t i = 0; i < a->window_action_count && i < ATOK_WINDOW_ACTION_MAX; ++i)
        adapter_owned[n++] = a->window_actions[i].selected_dictionary_id.data;
    atok_adapter_destroy(a);
    for (size_t i = 0; i < fixture_owned_count; ++i) {
        int adopted = 0;
        for (size_t j = 0; j < n; ++j)
            if (fixture_owned[i] == adapter_owned[j]) adopted = 1;
        if (!adopted) free(fixture_owned[i]);
    }
    fixture_owned_count = 0;
}

int main(void)
{
    struct { const char *name; int (*fn)(void); } tests[] = {
        {"happy", t_happy},
        {"prior-action-preserved", t_prior_action_preserved},
        {"no-revision", t_no_revision},
        {"body-mismatch", t_body_mismatch},
        {"prefix-empty", t_prefix_empty},
        {"preedit-mutate", t_preedit_mutate},
        {"action-overflow", t_action_overflow},
        {"capture-one-shot", t_capture_one_shot},
        {"republish-session-mismatch", t_republish_rejects_mismatched_capture},
        {"republish-empty-original", t_empty_original_must_not_republish},
        {"empty-to-nonempty-no-prepare", t_empty_to_nonempty_must_not_prepare},
        {"republish-requires-scope", t_requires_scope},
        {"republish-requires-current-span-scope", t_requires_current_span_scope},
        {"republish-requires-resource-scope", t_requires_resource_scope},
        {"rotation-select-restore", t_rotation_select_restore},
    };
    int fail = 0;
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; ++i) {
        int rc = tests[i].fn();
        printf("%s %s\n", rc ? "RED" : "GREEN", tests[i].name);
        fail |= rc != 0;
        teardown();
    }
    return fail ? 1 : 0;
}
