/* Host-only fixture for host_correction_select()/restore().
 *
 * It compiles the real src/host/le_host.c and src/host/atok_adapter.c, and
 * replaces only the LE if_SendEvent callback with a synthetic provider
 * selector. It never loads the product LE, opens a store, or touches a GUI.
 * It verifies only adapter-visible synchronous state. It cannot prove LE
 * internal slot/cache state or absence of COMMIT/FORWARD; output observation
 * belongs to the worker's outer scope.
 *
 * Build (repo root on the include path):
 *   gcc -std=c11 -Wall -Wextra -Werror -UNDEBUG \
 *     -ffunction-sections -fdata-sections \
 *     -I "$repo" -I "$repo/src/host" \
 *     -I "$ext/include" \
 *     select_restore_host_red.c \
 *     "$repo/src/host/atok_adapter.c" \
 *     -Wl,--gc-sections -o red_select_restore
 *
 * The file uses `#include "src/host/le_host.c"` if the repository root is on
 * the include path.  When placed at tests/unit/, the fallback include
 * "../../src/host/le_host.c" is used instead.
 *
 * Modes whose first positive operation is select/restore are RED against the
 * current stubs in le_host.c.  `capture-basic`, `output-seen`, `unknown-path`
 * and `session-mismatch` are control modes: they can pass even while select
 * and restore are unimplemented.  A negative-only fixture is therefore not a
 * valid RED discriminator.
 */
#define _GNU_SOURCE
#if defined(__has_include)
# if __has_include("src/host/le_host.c")
#  include "src/host/le_host.c"
# elif __has_include("../../src/host/le_host.c")
#  include "../../src/host/le_host.c"
# else
#  error "src/host/le_host.c not found"
# endif
#else
# include "../../src/host/le_host.c"
#endif

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Minimal replacements for the local-FOP/native-store backends. */
iml_methods_t _iml_methods;
iml_methods_wrapper_t _iml_methods_wrapper;
int host_native_mode(void){return 0;}
void *host_file_function(const char *name){(void)name;return NULL;}
int host_readonly_begin(uint32_t command){(void)command;return 0;}
int host_readonly_end(void){return 0;}

static host_session *S;
static unsigned cleanup_calls, event_calls;
static if_methods_t fake_methods;
static const UTFCHAR *expected_event_path;

#define PROVIDER_MAX 4
static atok_text prov_path[PROVIDER_MAX], prov_name[PROVIDER_MAX], prov_body[PROVIDER_MAX];
static int order[PROVIDER_MAX] = {0,1,2,3};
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
    UTFCHAR *p = owned_alloc((n + 1) * sizeof(*p));
    for (size_t i = 0; i < n; ++i) p[i] = (UTFCHAR)(unsigned char)ascii[i];
    return p;
}

enum behavior {
    B_NORMAL,          /* select/restore mutate selected path, body, revision */
    B_SELECT_BAD,      /* first event selects but publishes an empty body */
    B_RESTORE_NOOP,    /* second event (restore) does nothing */
    B_DISPLAY,         /* second event also changes a display-only field */
    B_INPUT_MUTATE,    /* first event also mutates the preedit */
    B_ROTATE           /* every event rotates the provider slot order */
};
static enum behavior behavior;

static void emit_window_action(void)
{
    int ints[] = {4, 0, (int)0x8c100001u, 0};
    /* The real host sets window_action_origin=3 around its select event. */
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

static int slot_for_provider(int provider)
{
    for (int slot = 0; slot < provider_count; ++slot)
        if (order[slot] == provider) return slot;
    return -1;
}

static void rotate_slots(void)
{
    int selected_provider = order[S->ui.electronic_selected];
    int first = order[0];
    for (int i = 1; i < provider_count; ++i) order[i - 1] = order[i];
    order[provider_count - 1] = first;
    int slot = slot_for_provider(selected_provider);
    assert(slot >= 0);
    S->ui.electronic_selected = slot;
    install_slots();
    S->ui.electronic_body = prov_body[selected_provider];
}

static void fake_send_event(iml_session session, IMInputEvent *event)
{
    ++event_calls;
    assert(session == &S->le && event && event->type == IM_EventAux);
    IMAuxDrawCallbackStruct *aux = event->aux.aux;
    assert(aux && aux->aux_index == 1);
    assert(aux->aux_name && !strcmp(aux->aux_name, "jp.co.justsystem.atokx3.BasicAux"));
    assert(aux->count_integer_values == 5 && aux->count_string_values == 1);
    assert(aux->integer_values && aux->string_values);
    const int *v = aux->integer_values;
    assert(v[0] == 5 && v[1] == 1 && (uint32_t)v[2] == 0x8c000002u);
    assert(v[3] != 0);
    assert(v[4] >= 0 && v[4] < S->ui.electronic_count);
    const IMText *path = &aux->string_values[0];
    if (expected_event_path) assert(path->text.utf_chars == expected_event_path);
    const atok_text *current = &S->ui.electronic_paths[v[4]];
    assert(path->encoding == UTF16_CODESET);
    assert(path->char_length >= 1 && path->text.utf_chars);
    assert(current->data && current->length == (size_t)path->char_length);
    assert(!memcmp(current->data, path->text.utf_chars,
                   current->length * sizeof(UTFCHAR)));

    if (behavior == B_RESTORE_NOOP && event_calls >= 2) return;

    int provider = order[v[4]];
    S->ui.electronic_selected = v[4];
    S->ui.electronic_body = prov_body[provider];
    ++S->ui.electronic_metadata_revision;
    ++S->ui.electronic_body_revision;

    if (behavior == B_SELECT_BAD && event_calls == 1) {
        S->ui.electronic_body = (atok_text){S->ui.electronic_body.data, 0};
        emit_window_action();
        return;
    }
    if (behavior == B_INPUT_MUTATE && event_calls == 1 && S->ui.preedit.data)
        S->ui.preedit.data[0] = 'z';
    if (behavior == B_DISPLAY && event_calls == 2) {
        UTFCHAR *text = owned_alloc(sizeof(*text));
        text[0] = 'x';
        S->ui.candidates[0] = (atok_text){text, 1};
    }
    if (behavior == B_ROTATE) rotate_slots();
    emit_window_action();
}

static void *cleanup(iml_session session)
{
    assert(session == &S->le);
    ++cleanup_calls;
    return NULL;
}

static void arm_key(void)
{
    atok_adapter_key_transaction_begin(&S->ui);
    S->ui.electronic_key_observed = 7;
    atok_adapter_key_transaction_finish(&S->ui, 1);
    assert(S->ui.electronic_key_granted);
}

static void setup(int count, int duplicate_path)
{
    memset(&sessions[0], 0, sizeof sessions[0]);
    S = &sessions[0];
    S->id = 7;
    atok_adapter_init(&S->ui, NULL, S);
    memset(owned, 0, sizeof owned);
    owned_count = 0;
    behavior = B_NORMAL;
    event_calls = cleanup_calls = 0;
    provider_count = count;
    order[0] = 0; order[1] = 1; order[2] = 2; order[3] = 3;

    prov_path[0] = (atok_text){make_text("/D0"), 3};
    prov_path[1] = (atok_text){make_text("/D1"), 3};
    prov_path[2] = (atok_text){make_text(duplicate_path ? "/D1" : "/D2"), 3};
    prov_path[3] = (atok_text){make_text("/D2"), 3};
    prov_name[0] = (atok_text){make_text("D0"), 2};
    prov_name[1] = (atok_text){make_text("D1"), 2};
    prov_name[2] = (atok_text){make_text("D2"), 2};
    prov_name[3] = (atok_text){make_text("D3"), 2};
    prov_body[0] = (atok_text){make_text("B0"), 2};
    prov_body[1] = (atok_text){make_text("B1"), 2};
    prov_body[2] = (atok_text){make_text("B2"), 2};
    prov_body[3] = (atok_text){make_text("B3"), 2};

    UTFCHAR *preedit = make_text("ab");
    uint32_t *feedback = owned_alloc(2 * sizeof(*feedback));
    feedback[0] = 1; feedback[1] = 2;
    UTFCHAR *heading = make_text("ax");
    UTFCHAR *prefix = make_text("a");
    atok_adapter *a = &S->ui;
    a->focused = 1; a->caret = 1;
    a->preedit = (atok_text){preedit, 2};
    a->preedit_feedback = feedback;
    a->electronic_heading = (atok_text){heading, 2};
    a->electronic_lookup_prefix = (atok_text){prefix, 1};
    a->electronic_metadata_revision = 10;
    a->electronic_body_revision = 20;
    install_slots();
    a->electronic_selected = 0;
    a->electronic_body = prov_body[0];

    fake_methods = (if_methods_t){0};
    fake_methods.if_SendEvent = fake_send_event;
    methods = &fake_methods;
    callbacks.iml_delete = cleanup;
    arm_key();
}

static void teardown(host_correction_capture *capture)
{
    if (capture) host_correction_clear(capture);
    atok_adapter *a = &S->ui;
    /* The fixture assigns borrowed provider buffers directly.  Zero every
     * text field before destroy so adapter_destroy does not free them; then
     * free each allocation exactly once through the owned list. */
    a->preedit = (atok_text){0};
    a->preedit_feedback = NULL;
    for (int i = 0; i < 10; ++i) {
        a->electronic_paths[i] = (atok_text){0};
        a->electronic_names[i] = (atok_text){0};
    }
    for (int i = 0; i < 9; ++i) {
        a->candidates[i] = (atok_text){0};
        a->comments[i] = (atok_text){0};
    }
    a->electronic_heading = (atok_text){0};
    a->electronic_body = (atok_text){0};
    a->electronic_lookup_prefix = (atok_text){0};
    atok_adapter_destroy(a);
    for (unsigned i = 0; i < owned_count; ++i) free(owned[i]);
    owned_count = 0;
    memset(owned, 0, sizeof owned);
}

static int no_origin3_actions(void)
{
    if (S->ui.window_action_overflow) return 0;
    for (size_t i = 0; i < S->ui.window_action_count; ++i)
        if (S->ui.window_actions[i].origin == 3) return 0;
    return 1;
}

static int only_origin1_action(void)
{
    if (S->ui.window_action_overflow || S->ui.window_action_count != 1) return 0;
    const atok_window_action *w = &S->ui.window_actions[0];
    return w->origin == 1 && w->family == 2 && w->kind == 1;
}

static int begin_capture(host_correction_capture *c, const char *mode)
{
    if (host_correction_capture_begin(S, c) != 0) {
        fprintf(stderr, "RED %s: capture_begin failed before select/restore\n", mode);
        return 0;
    }
    return 1;
}

static IMText path_text(const atok_text *path)
{
    IMText t = {.encoding = UTF16_CODESET, .char_length = (int)path->length};
    t.text.utf_chars = path->data;
    return t;
}

static uint32_t seq_value;

static int run_capture_basic(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    int ok = begin_capture(&c, "capture-basic");
    if (ok) ok = c.active && c.allowed_count == 3 && c.original_body.data != S->ui.electronic_body.data;
    if (ok) ok = !S->ui.electronic_key_granted;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED capture-basic: capture contract not satisfied\n");
    return ok ? 0 : 1;
}

static int run_output_seen(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    int ok = begin_capture(&c, "output-seen");
    if (ok) ok = host_correction_verify(S, &c, 1) == HOST_CORRECTION_OUTPUT_SEEN;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED output-seen: output flag was not classified\n");
    return ok ? 0 : 1;
}

static int run_unknown_path(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    int ok = begin_capture(&c, "unknown-path");
    IMText unknown = path_text(&prov_path[0]);
    UTFCHAR missing[] = {'/', 'D', 'X'};
    unknown.text.utf_chars = missing; unknown.char_length = 3;
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &unknown) < 0;
    if (ok) ok = event_calls == 0 && no_origin3_actions();
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_EXACT;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED unknown-path: rejected path changed state or sent an event\n");
    return ok ? 0 : 1;
}

static int run_select_restore(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    int ok = begin_capture(&c, "select-restore");
    IMText p1 = path_text(&prov_path[1]);
    IMText p0 = path_text(&prov_path[0]);
    /* Caller storage is deliberately distinct from the captured owned copy. */
    expected_event_path = c.allowed_paths[1].data;
    if (ok) ok = expected_event_path != p1.text.utf_chars;
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) == 0;
    expected_event_path = NULL;
    if (ok) ok = event_calls == 1 && cleanup_calls == 1;
    if (ok) ok = S->ui.electronic_paths[S->ui.electronic_selected].data &&
        S->ui.electronic_paths[S->ui.electronic_selected].length == 3 &&
        !memcmp(S->ui.electronic_paths[S->ui.electronic_selected].data, p1.text.utf_chars, 3*sizeof(UTFCHAR));
    if (ok) ok = S->ui.electronic_body.data && S->ui.electronic_body.length == 2 &&
        !memcmp(S->ui.electronic_body.data, prov_body[1].data, 2*sizeof(UTFCHAR));
    if (ok) ok = no_origin3_actions();
    if (ok) ok = host_correction_restore(S, &c, ++seq_value) == 0;
    if (ok) ok = event_calls == 2 && cleanup_calls == 2;
    if (ok) ok = S->ui.electronic_paths[S->ui.electronic_selected].data &&
        S->ui.electronic_paths[S->ui.electronic_selected].length == 3 &&
        !memcmp(S->ui.electronic_paths[S->ui.electronic_selected].data, p0.text.utf_chars, 3*sizeof(UTFCHAR));
    if (ok) ok = S->ui.electronic_body.data && S->ui.electronic_body.length == 2 &&
        !memcmp(S->ui.electronic_body.data, prov_body[0].data, 2*sizeof(UTFCHAR));
    if (ok) ok = no_origin3_actions();
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_EXACT;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED select-restore: fixed select/restore path proof missing\n");
    return ok ? 0 : 1;
}

static int run_restore_noop(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    int ok = begin_capture(&c, "restore-noop");
    if (ok) ok = host_correction_restore(S, &c, ++seq_value) == 0;
    if (ok) ok = event_calls == 0 && cleanup_calls == 0;
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_EXACT;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED restore-noop: already-selected original path was not a pure no-op\n");
    return ok ? 0 : 1;
}

static int run_index_rotation(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    behavior = B_ROTATE;
    int ok = begin_capture(&c, "index-rotation");
    IMText p1 = path_text(&prov_path[1]);
    IMText p0 = path_text(&prov_path[0]);
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) == 0;
    if (ok) ok = S->ui.electronic_selected != 1; /* slot rotation really happened */
    if (ok) ok = S->ui.electronic_paths[S->ui.electronic_selected].length == 3 &&
        !memcmp(S->ui.electronic_paths[S->ui.electronic_selected].data, p1.text.utf_chars, 3*sizeof(UTFCHAR));
    if (ok) ok = host_correction_restore(S, &c, ++seq_value) == 0;
    if (ok) ok = S->ui.electronic_paths[S->ui.electronic_selected].length == 3 &&
        !memcmp(S->ui.electronic_paths[S->ui.electronic_selected].data, p0.text.utf_chars, 3*sizeof(UTFCHAR));
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_EXACT;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED index-rotation: restore used a saved slot index instead of path identity\n");
    return ok ? 0 : 1;
}

static int run_action_preserve(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    atok_adapter_window_actions_begin(&S->ui, 1);
    emit_window_action();
    int ok = only_origin1_action();
    if (ok) ok = begin_capture(&c, "action-preserve");
    IMText p1 = path_text(&prov_path[1]);
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) == 0;
    if (ok) ok = only_origin1_action() && S->ui.window_action_origin == 1;
    if (ok) ok = host_correction_restore(S, &c, ++seq_value) == 0;
    if (ok) ok = only_origin1_action() && S->ui.window_action_origin == 1;
    if (ok) ok = no_origin3_actions();
    teardown(&c);
    if (!ok) fprintf(stderr, "RED action-preserve: select leaked an origin-3 action or deleted origin-1 actions\n");
    return ok ? 0 : 1;
}

static int run_select_fail_restore(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    behavior = B_SELECT_BAD;
    int ok = begin_capture(&c, "select-fail-restore");
    IMText p1 = path_text(&prov_path[1]);
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) < 0;
    if (ok) ok = event_calls == 1 && cleanup_calls == 1;
    if (ok) ok = no_origin3_actions();
    if (ok) ok = host_correction_restore(S, &c, ++seq_value) == 0;
    if (ok) ok = event_calls == 2 && cleanup_calls == 2;
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_EXACT;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED select-fail-restore: restore was not attempted/valid after a select failure\n");
    return ok ? 0 : 1;
}

static int run_restore_fail(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    behavior = B_RESTORE_NOOP;
    int ok = begin_capture(&c, "restore-fail");
    IMText p1 = path_text(&prov_path[1]);
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) == 0;
    if (ok) ok = host_correction_restore(S, &c, ++seq_value) < 0;
    if (ok) ok = event_calls == 2;
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_INPUT_UNPROVEN;
    unsigned before = event_calls;
    if (ok) host_correction_abort(S, &c);
    if (ok) ok = event_calls == before && !c.active;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED restore-fail: failure was not classified/aborted without another select\n");
    return ok ? 0 : 1;
}

static int run_input_mutation(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    behavior = B_INPUT_MUTATE;
    int ok = begin_capture(&c, "input-mutation");
    IMText p1 = path_text(&prov_path[1]);
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) < 0;
    if (ok) ok = event_calls == 1 && S->ui.preedit.data[0] == 'z';
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_INPUT_UNPROVEN;
    if (ok) ok = no_origin3_actions();
    teardown(&c);
    if (!ok) fprintf(stderr, "RED input-mutation: select did not reject LE input mutation\n");
    return ok ? 0 : 1;
}

static int run_display_only(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    behavior = B_DISPLAY;
    int ok = begin_capture(&c, "display-only");
    IMText p1 = path_text(&prov_path[1]);
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) == 0;
    if (ok) ok = host_correction_restore(S, &c, ++seq_value) == 0;
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_DETAIL_ONLY;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED display-only: display-only mismatch was not DETAIL_ONLY\n");
    return ok ? 0 : 1;
}

static int run_duplicate_path(void)
{
    host_correction_capture c = {0};
    setup(4, 1); /* slots: D0,D1,D1,D2; two providers share /D1 */
    int ok = begin_capture(&c, "duplicate-path");
    if (ok) ok = c.allowed_count == 3; /* deduplicated allowed set */
    IMText p1 = path_text(&prov_path[1]);
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) < 0;
    if (ok) ok = event_calls == 0;
    IMText p2 = path_text(&prov_path[3]);
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p2) == 0;
    if (ok) ok = event_calls == 1;
    if (ok) ok = host_correction_restore(S, &c, ++seq_value) == 0;
    if (ok) ok = host_correction_verify(S, &c, 0) == HOST_CORRECTION_EXACT;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED duplicate-path: ambiguous path was selected or unique path was rejected\n");
    return ok ? 0 : 1;
}

static int run_session_mismatch(void)
{
    host_correction_capture c = {0};
    setup(3, 0);
    int ok = begin_capture(&c, "session-mismatch");
    host_session other = *S;
    other.id = 8;
    IMText p1 = path_text(&prov_path[1]);
    if (ok) ok = host_correction_select(&other, &c, ++seq_value, &p1) < 0;
    if (ok) ok = host_correction_select(S, &c, ++seq_value, &p1) == 0;
    teardown(&c);
    if (!ok) fprintf(stderr, "RED session-mismatch: capture was usable through a different host_session\n");
    return ok ? 0 : 1;
}

typedef int (*run_fn)(void);
struct mode { const char *name; run_fn fn; int control_only; };
static const struct mode modes[] = {
    {"capture-basic", run_capture_basic, 1},
    {"output-seen", run_output_seen, 1},
    {"unknown-path", run_unknown_path, 1},
    {"session-mismatch", run_session_mismatch, 0},
    {"select-restore", run_select_restore, 0},
    {"restore-noop", run_restore_noop, 0},
    {"index-rotation", run_index_rotation, 0},
    {"action-preserve", run_action_preserve, 0},
    {"select-fail-restore", run_select_fail_restore, 0},
    {"restore-fail", run_restore_fail, 0},
    {"input-mutation", run_input_mutation, 0},
    {"display-only", run_display_only, 0},
    {"duplicate-path", run_duplicate_path, 0},
};

int main(int argc, char **argv)
{
    const char *which = argc > 1 ? argv[1] : "all";
    int failures = 0, control_failures = 0;
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
        if (strcmp(which, "all") && strcmp(which, modes[i].name)) continue;
        int rc = modes[i].fn();
        if (rc) {
            ++failures;
            if (modes[i].control_only) ++control_failures;
        } else {
            fprintf(stderr, "PASS %s\n", modes[i].name);
        }
    }
    if (!strcmp(which, "all"))
        fprintf(stderr, "SUMMARY failures=%d control_failures=%d\n", failures, control_failures);
    return failures ? 1 : 0;
}
