/* Diagnostic only: use the supplied IIIMF headers, never guess ABI layouts. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <errno.h>
#include <signal.h>
#include <ucontext.h>
#include <execinfo.h>
#include <iconv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* configure normally supplies this fixed-width protocol type via syscfg.h. */
typedef uint32_t CARD32BIT;
#include "iml/SunIM.h"
#include "iml/iml_fop.h"
#include "../../src/host/atok_adapter.h"

extern iml_methods_t _iml_methods;
extern iml_methods_wrapper_t _iml_methods_wrapper;

/* Experimental loader instrumentation, enabled only by PROBE_TRACE_LOADER.
 * Counts public dlopen/dlclose calls in this process; not a general loader API.
 */
static struct { void *handle; unsigned refs; } handles[128];
static void *le_module;
static void *core_module;
/* Prototype objects keyed by input-session identity, not one global UI cache.
 * Diagnostic harness is synchronous; this registry is not a concurrent server.
 */
static void adapter_output(void *, atok_output_kind, const void *);
static struct { iml_session session; atok_adapter adapter; } adapter_entries[16];
static atok_adapter *adapter_for(iml_session session)
{
    for (int i = 0; i < 16; ++i) {
        if (adapter_entries[i].session == session) return &adapter_entries[i].adapter;
        if (!adapter_entries[i].session) {
            adapter_entries[i].session = session;
            atok_adapter_init(&adapter_entries[i].adapter, adapter_output, session);
            return &adapter_entries[i].adapter;
        }
    }
    fputs("adapter session registry exhausted\n", stderr);
    _Exit(9);
}
static void adapter_remove(iml_session session)
{
    for (int i = 0; i < 16; ++i) {
        if (adapter_entries[i].session == session) {
            atok_adapter_destroy(&adapter_entries[i].adapter);
            adapter_entries[i].session = NULL;
            return;
        }
    }
}
/* Trace negotiated LE metadata, calling the supplied setter unchanged. */
#define TRACE_AUX_SETTER(function, symbol, label) \
    int function(void *, int) __asm__(symbol); \
    int function(void *self, int value) { \
        int (*real)(void *, int) = dlsym(le_module, symbol); \
        int result = real(self, value); \
        if (getenv("PROBE_TRACE_ENGINE")) \
            printf("aux_metadata %s=%#x result=%d\n", label, (unsigned)value, result); \
        return result; \
    }
TRACE_AUX_SETTER(trace_aux_list_version, "_ZN14CAtokAuxInfoDT18SetVersion_AuxListEi", "list_version")
TRACE_AUX_SETTER(trace_aux_negotiate_version, "_ZN14CAtokAuxInfoDT20SetVersion_NegotiateEi", "negotiate_version")
TRACE_AUX_SETTER(trace_aux_func_flag, "_ZN14CAtokAuxInfoDT11SetFuncFlagEi", "func_flag")
#undef TRACE_AUX_SETTER
void trace_redisplay(void *) __asm__("_ZN8CManager10reDispProcEv");
void trace_redisplay(void *self)
{
    void (*real)(void *) = dlsym(core_module, "_ZN8CManager10reDispProcEv");
    if (getenv("PROBE_TRACE_ENGINE")) {
        uint16_t mode, submode, current, maximum;
        memcpy(&mode, (char *)self + 0x30, sizeof(mode));
        memcpy(&submode, (char *)self + 0x32, sizeof(submode));
        memcpy(&current, (char *)self + 0xf56, sizeof(current));
        memcpy(&maximum, (char *)self + 0xf58, sizeof(maximum));
        printf("core_redisplay mode=%u submode=%u current=%u maximum=%u\n", mode, submode, current, maximum);
    }
    real(self);
}
int trace_show(void *, int, int) __asm__("_ZN12CUILookupMng4ShowEii");
int trace_show(void *self, int a, int b)
{
    int (*real)(void *, int, int) = dlsym(le_module, "_ZN12CUILookupMng4ShowEii");
    int result = real(self, a, b);
    if (getenv("PROBE_TRACE_ENGINE")) {
        int showing;
        memcpy(&showing, (char *)self + 0x64, sizeof(showing));
        printf("lookup_show self=%p args=%d,%d result=%d showing_after=%d\n", self, a, b, result, showing);
    }
    return result;
}
int trace_showing(void *) __asm__("_ZN12CUILookupMng9IsShowingEv");
int trace_showing(void *self)
{
    int (*real)(void *) = dlsym(le_module, "_ZN12CUILookupMng9IsShowingEv");
    int result = real(self);
    int standard;
    memcpy(&standard, (char *)self + 0x68, sizeof(standard));
    int effective = result;
    if (getenv("PROBE_LOOKUP_BRIDGE")) effective = result || standard;
    if (getenv("PROBE_TRACE_ENGINE"))
        printf("lookup_is_showing self=%p result=%d standard=%d effective=%d\n", self, result, standard, effective);
    return effective;
}
int trace_hide(void *, int) __asm__("_ZN12CUILookupMng4HideEi");
int trace_hide(void *self, int mode)
{
    int (*real)(void *, int) = dlsym(le_module, "_ZN12CUILookupMng4HideEi");
    if (getenv("PROBE_TRACE_ENGINE")) printf("lookup_hide self=%p mode=%d\n", self, mode);
    return real(self, mode);
}
int trace_keycode(void *, int, int, int) __asm__("_ZN20CAtokEventKeyListMng16IIimpKeyCode2AAJEiii");
int trace_keycode(void *self, int code, int character, int modifiers)
{
    int (*real)(void *, int, int, int) = dlsym(le_module, "_ZN20CAtokEventKeyListMng16IIimpKeyCode2AAJEiii");
    int result = real(self, code, character, modifiers);
    if (getenv("PROBE_TRACE_ENGINE"))
        printf("translate_key code=%d char=%d modifiers=%d aaj=%#x\n", code, character, modifiers, result);
    return result;
}
int trace_engine(void *, int, void *) __asm__("_ZN15CAtokSessionMng19CommunicateEngineSCEiP16_tagATOKCEPACKET");
int trace_engine(void *self, int operation, void *packet)
{
    int (*real)(void *, int, void *) = dlsym(le_module, "_ZN15CAtokSessionMng19CommunicateEngineSCEiP16_tagATOKCEPACKET");
    if (operation == 0x336 && getenv("PROBE_SELECT_EX")) {
        puts("experimental selection operation remap 0x336 -> 0x338");
        operation = 0x338;
    }
    if (getenv("PROBE_TRACE_ENGINE")) {
        void *engine;
        memcpy(&engine, (char *)self + 0x8c, sizeof(engine));
        if (engine) {
            uint32_t magic;
            memcpy(&magic, (char *)engine + 0x2a9c, sizeof(magic));
            if (magic == 0x4b4f5441u) {
                uint16_t mode, submode, cursor;
                memcpy(&mode, (char *)engine + 0x30, sizeof(mode));
                memcpy(&submode, (char *)engine + 0x32, sizeof(submode));
                memcpy(&cursor, (char *)engine + 0xf56, sizeof(cursor));
                printf("core_before operation=%#x mode=%u submode=%u cursor=%u\n", operation, mode, submode, cursor);
            }
        }
        /* Only diagnostic byte offsets established by the supplied disassembly. */
        uint16_t key, index;
        memcpy(&key, (char *)packet + 2, sizeof(key));
        memcpy(&index, (char *)packet + 0x100, sizeof(index));
        printf("engine_call operation=%#x key_word=%#x index_word=%u\n", operation, key, index);
    }
    int result = real(self, operation, packet);
    if (getenv("PROBE_TRACE_ENGINE")) {
        uint16_t length, current, count;
        memcpy(&length, (char *)packet + 0x4e, sizeof(length));
        memcpy(&current, (char *)packet + 0x16, sizeof(current));
        memcpy(&count, (char *)packet + 0x14, sizeof(count));
        printf("engine_return operation=%#x result=%d commit_length=%u lookup_count=%u lookup_current=%u\n",
               operation, result, length, count, current);
    }
    return result;
}
void *dlopen(const char *path, int flags)
{
    static void *(*real_open)(const char *, int);
    if (!real_open) real_open = dlsym(RTLD_NEXT, "dlopen");
    void *handle = real_open(path, flags);
    if (handle && path && !strcmp(path, "/opt/atokx3/lib/server/atokx3core.so")) core_module = handle;
    if (getenv("PROBE_TRACE_LOADER") && handle) {
        for (int i = 0; i < 128; ++i) {
            if (handles[i].handle == handle || !handles[i].handle) {
                handles[i].handle = handle;
                ++handles[i].refs;
                printf("loader_open path=%s handle=%p refs=%u\n", path ? path : "<main>", handle, handles[i].refs);
                break;
            }
        }
    }
    return handle;
}
int probe_dlclose(void *handle) __asm__("dlclose");
int probe_dlclose(void *handle)
{
    static int (*real_close)(void *);
    if (!real_close) real_close = dlsym(RTLD_NEXT, "dlclose");
    int slot = -1;
    if (getenv("PROBE_TRACE_LOADER")) {
        for (int i = 0; handle && i < 128; ++i) if (handles[i].handle == handle) { slot = i; break; }
        printf("loader_close handle=%p tracked_refs=%d\n", handle, slot < 0 ? -1 : (int)handles[slot].refs);
        if ((!handle || (slot >= 0 && !handles[slot].refs)) && getenv("PROBE_GUARD_DLCLOSE")) {
            puts("loader_close rejected exhausted handle (experimental guard)");
            return -1;
        }
    }
    int result = real_close(handle);
    if (slot >= 0 && result == 0 && handles[slot].refs) --handles[slot].refs;
    return result;
}

static void abort_checkpoint(const char *name)
{
    const char *abort_at = getenv("PROBE_ABORT_AT");
    if (abort_at && !strcmp(abort_at, name)) {
        printf("abort_checkpoint=%s signal=SIGKILL\n", name);
        if (kill(getpid(), SIGKILL) < 0) { perror("kill"); _Exit(8); }
        _Exit(8); /* Must not continue if namespace PID 1 ignores the signal. */
    }
}

static void log_text(const char *label, IMText *text)
{
    if (!text) { printf("%s <null>\n", label); return; }
    printf("%s encoding=%d length=%u text=", label, text->encoding, text->char_length);
    if (text->encoding == UTF16_CODESET && text->text.utf_chars) {
        char output[8192] = {0};
        char *in = (char *)text->text.utf_chars, *out = output;
        size_t in_left = text->char_length * sizeof(UTFCHAR), out_left = sizeof(output) - 1;
        iconv_t cd = iconv_open("UTF-8", "UTF-16LE");
        if (cd != (iconv_t)-1) {
            if (iconv(cd, &in, &in_left, &out, &out_left) == (size_t)-1)
                printf("<iconv-error>");
            iconv_close(cd);
            printf("%s", output);
        }
    }
    putchar('\n');
}

static void adapter_output(void *user, atok_output_kind kind, const void *data)
{
    if (kind == ATOK_COMMIT) {
        printf("commit_session=%p\n", user);
        log_text("commit", (IMText *)data);
        abort_checkpoint("commit-callback");
    } else {
        const IMKeyEventStruct *key = data;
        printf("forwarded_key code=%d char=%d modifiers=%d\n", key->keyCode, key->keyChar, key->modifier);
    }
}
iml_inst *iml_execute_iml_wrapper(iml_session_t *session, iml_inst **head)
{
    atok_adapter *adapter = adapter_for(session);
    for (iml_inst *p = *head; p; p = p->next) {
        unsigned op = p->opcode & ~IMM_CB_RESULT_REQUIRED;
        void *operand = &p->operand; /* IML stores data inline, not through a pointer. */
        printf("instruction opcode=%u reply_required=%d\n", op, !!(p->opcode & IMM_CB_RESULT_REQUIRED));
        if (atok_adapter_instruction(adapter, op, operand) < 0) {
            fprintf(stderr, "adapter rejected instruction opcode=%u\n", op);
            _Exit(9);
        }
        if (op == IMM_PREEDIT_DRAW) {
            IMPreeditDrawCallbackStruct *draw = operand;
            printf("preedit caret=%d change=%d,%d\n", draw->caret, draw->chg_first, draw->chg_length);
            log_text("preedit", draw->text);
        }
        if (op == IMM_STATUS_DRAW) log_text("status", ((IMStatusDrawCallbackStruct *)operand)->text);
        if (op == IMM_SET_STATUS) printf("conversion_status=%d\n", *(int *)operand);
        if (op == IMM_LOOKUP_START) {
            IMLookupStartCallbackStruct *start = operand;
            start->whoIsMaster = IMIsMaster;
            start->CBPreference = start->IMPreference;
        }
        if (op == IMM_LOOKUP_DRAW) {
            IMLookupDrawCallbackStruct *draw = operand;
            adapter->total = draw->index_of_first_candidate + draw->n_choices;
            printf("lookup count=%d first=%d last=%d current=%d\n", draw->n_choices,
                   draw->index_of_first_candidate, draw->index_of_last_candidate,
                   draw->index_of_current_candidate);
            for (int i = 0; i < draw->n_choices; ++i) {
                log_text("candidate", draw->choices[i].value);
                log_text("label", draw->choices[i].label);
            }
        }
        if (op == IMM_AUX_DRAW_2) {
            IMAuxDrawCallbackStruct *draw = operand;
            printf("aux_draw name=%s integers=%d values=", draw->aux_name ? draw->aux_name : "<null>", draw->count_integer_values);
            for (int i = 0; draw->integer_values && i < draw->count_integer_values && i < 12; ++i)
                printf("%s%#x", i ? "," : "", (unsigned)draw->integer_values[i]);
            putchar('\n');
            if (getenv("PROBE_TRACE_ENGINE")) {
                for (int i=0; draw->string_values && i<draw->count_string_values; ++i) {
                    printf("aux_string index=%d ",i);
                    log_text("value",&draw->string_values[i]);
                }
            }
            if (draw->aux_name && !strcmp(draw->aux_name, "jp.co.justsystem.atokx3.BasicAux") &&
                draw->integer_values && draw->count_integer_values >= 4) {
                int *v = draw->integer_values;
                unsigned command = (unsigned)v[2];
                if (command == 0x81101001u || command == 0x81101002u) {
                    printf("aux_lookup_visible=%d\n", adapter->visible);
                } else if (command == 0x81101003u && draw->count_integer_values >= 8) {
                    printf("aux_lookup_page total=%d ordinal=%d page_count=%d page_ordinal=%d visible=%d\n",
                           v[4], v[5], v[6], v[7], adapter->visible);
                    for (int i = 0; i < v[6] && i < 9 && i < draw->count_string_values; ++i)
                        log_text("aux_candidate", &draw->string_values[i]);
                } else if (command == 0x81101004u && draw->count_integer_values >= 6) {
                    printf("aux_lookup_current ordinal=%d page_ordinal=%d visible=%d\n", v[4], v[5], adapter->visible);
                }
            }
        }
    }
    return NULL;
}

/* Local-only probe has no remote file-change listener or AUX client. */
char *secure_pathname(char *path) { return path; }
static int add_listener(iml_session s, char *name, void *listener, void *value)
{
    (void)s; (void)listener; (void)value;
    printf("listener not installed (local diagnostic): %s\n", name);
    return 0;
}
static int delete_listener(iml_session s, int id) { (void)s; return id; }
static void *get_value(iml_session s, char *name, void *value)
{ (void)s; (void)value; printf("getvalue name=%s -> NULL\n", name); return NULL; }
static void set_value(iml_session s, char *name, void *value)
{ (void)s; printf("setvalue name=%s value=%p\n", name, value); }

static IMText *new_cache(int length)
{
    IMText *text = calloc(1, sizeof(*text));
    text->encoding = UTF16_CODESET;
    text->text.utf_chars = calloc(length, sizeof(UTFCHAR));
    text->feedback = calloc(length, sizeof(IMFeedbackList));
    for (int i = 0; i < length; ++i)
        text->feedback[i].feedbacks = calloc(DEFAULTFeedbackSize, sizeof(IMFeedback));
    return text;
}
static void send_key(if_methods_t *methods, iml_session session, int code, int character)
{
    IMKeyEventStruct key = {code, character, 0, 0};
    IMInputEvent event = {0};
    event.keylist.type = IM_EventKeyList;
    event.keylist.n_key = 1;
    event.keylist.keylist = &key;
    printf("send_key code=%d char=%d\n", code, character);
    methods->if_SendEvent(session, &event);
    session->If->m->iml_delete(session);
}
static void send_lookup_action(if_methods_t *methods, iml_session session, int action, int ordinal)
{
    if (getenv("PROBE_AUX_VISIBLE_ONLY")) {
        atok_request request;
        if (atok_adapter_lookup(adapter_for(session), action, ordinal, &request) < 0) {
            fputs("adapter rejected lookup request\n", stderr);
            _Exit(9);
        }
        printf("send_aux_lookup action=%d ordinal=%d\n", action, ordinal);
        methods->if_SendEvent(session, &request.event);
        session->If->m->iml_delete(session);
        return;
    }
    /* Retain unsafe historical diagnostic experiments only without strict UI. */
    int values[] = {6, 0, (int)0x81001001u, 0, action, ordinal};
    IMAuxDrawCallbackStruct aux = {"jp.co.justsystem.atokx3.BasicAux", 1, 6, values, 0, NULL};
    IMInputEvent event = {0};
    event.aux.type = IM_EventAuxSet;
    event.aux.aux = &aux;
    printf("send_aux_lookup action=%d ordinal=%d\n", action, ordinal);
    methods->if_SendEvent(session, &event);
    session->If->m->iml_delete(session);
}
static void send_sequence(if_methods_t *methods, iml_session session, const char *sequence)
{
    atok_adapter *adapter = adapter_for(session);
    char *copy = strdup(sequence), *save = NULL;
    for (char *token = strtok_r(copy, ",", &save); token; token = strtok_r(NULL, ",", &save)) {
        if (!strcmp(token, "SPACE")) send_key(methods, session, IM_VK_SPACE, ' ');
        else if (!strcmp(token, "ENTER")) send_key(methods, session, IM_VK_ENTER, '\n');
        else if (!strcmp(token, "UP")) send_key(methods, session, IM_VK_UP, 0);
        else if (!strcmp(token, "DOWN")) send_key(methods, session, IM_VK_DOWN, 0);
        else if (!strcmp(token, "UPCHAR")) send_key(methods, session, IM_VK_UP, IM_VK_UP);
        else if (!strcmp(token, "UPSYM")) send_key(methods, session, IM_VK_UP, 0xff52);
        else if (!strcmp(token, "DOWNSYM")) send_key(methods, session, IM_VK_DOWN, 0xff54);
        else if (!strcmp(token, "ESC")) send_key(methods, session, IM_VK_ESCAPE, 0xff1b);
        else if (!strcmp(token, "BACKSPACE")) send_key(methods, session, IM_VK_BACK_SPACE, 0xff08);
        else if (!strcmp(token, "END")) send_key(methods, session, IM_VK_END, 0xff57);
        else if (!strcmp(token, "PAGEUP")) send_key(methods, session, IM_VK_PAGE_UP, 0xff55);
        else if (!strcmp(token, "PAGEDOWN")) send_key(methods, session, IM_VK_PAGE_DOWN, 0xff56);
        else if (!strcmp(token, "UNFOCUS")) {
            atok_adapter_focus(adapter, 0);
            methods->if_UnsetSCFocus(session);
            session->If->m->iml_delete(session);
            printf("focus_checkpoint focused=0 aux_lookup_visible=%d\n", adapter->visible);
        } else if (!strcmp(token, "FOCUS")) {
            atok_adapter_focus(adapter, 1);
            methods->if_SetSCFocus(session);
            session->If->m->iml_delete(session);
            printf("focus_checkpoint focused=1 aux_lookup_visible=%d\n", adapter->visible);
        } else if (!strncmp(token, "TYPE:", 5)) {
            const char *word = token + 5;
            if (!*word || strspn(word, "abcdefghijklmnopqrstuvwxyz") != strlen(word)) {
                fprintf(stderr, "unsupported romaji token: %s\n", token);
                _Exit(7);
            }
            for (const char *p = word; *p; ++p)
                send_key(methods, session, *p - 'a' + IM_VK_A, *p);
        }
        else if (!strcmp(token, "AUXPREV") || !strcmp(token, "AUXNEXT") ||
                 !strcmp(token, "AUXPAGEUP") || !strcmp(token, "AUXPAGEDOWN")) {
            if (getenv("PROBE_AUX_VISIBLE_ONLY") && !adapter->visible) {
                printf("reject_aux_selection token=%s reason=lookup-not-visible\n", token);
                continue;
            }
            int action = !strcmp(token, "AUXPREV") ? 5 : !strcmp(token, "AUXNEXT") ? 4 :
                         !strcmp(token, "AUXPAGEUP") ? 7 : 6;
            send_lookup_action(methods, session, action, 0);
        } else if (!strncmp(token, "AUXSELECT", 9) || !strncmp(token, "AUXCOMMIT", 9)) {
            char *end;
            long ordinal = strtol(token + 9, &end, 10);
            if (!token[9] || *end || ordinal < 1 || ordinal > adapter->total) {
                printf("reject_aux_selection token=%s reason=out-of-range limit=%d\n", token, adapter->total);
                continue;
            }
            if (getenv("PROBE_AUX_VISIBLE_ONLY") && !adapter->visible) {
                printf("reject_aux_selection token=%s reason=lookup-not-visible\n", token);
                continue;
            }
            /* Transport ABI is public; this ATOK payload is disassembly-derived.
             * SVL_Lookup_SendEvent: command at int[2], action at [4], ordinal at [5].
             */
            send_lookup_action(methods, session, !strncmp(token, "AUXSELECT", 9) ? 2 : 1, (int)ordinal);
        }
        else if (strlen(token) == 1 && token[0] >= '0' && token[0] <= '9')
            send_key(methods, session, token[0], token[0]);
        else if (!strcmp(token, "RESET")) {
            IMText *text = methods->if_ResetSC(session);
            log_text("reset_return", text);
            session->If->m->iml_delete(session);
            printf("reset_checkpoint aux_lookup_visible=%d\n", adapter->visible);
        } else { fprintf(stderr, "unsupported sequence token: %s\n", token); _Exit(7); }
    }
    free(copy);
}

static void register_basic_aux(if_methods_t *methods, iml_session session)
{
    /* Minimal identity message, not a full negotiated AUX client. */
    atok_request request;
    atok_adapter_identity(&request);
    puts("send_aux_identity BasicAux (minimal diagnostic registration)");
    methods->if_SendEvent(session, &request.event);
    session->If->m->iml_delete(session);
}

static void send_aux_handshake(if_methods_t *methods, iml_session session)
{
    const char *plan = getenv("PROBE_AUX_HANDSHAKE");
    if (!plan) return;
    char *copy = strdup(plan), *save = NULL;
    for (char *step = strtok_r(copy, ",", &save); step; step = strtok_r(NULL, ",", &save)) {
        int values[7] = {5, 0, 1, 0, 1};
        UTFCHAR generic[] = u"jp.co.justsystem.atokx3.GenericAux";
        UTFCHAR basic[] = u"jp.co.justsystem.atokx3.BasicAux";
        IMText domains[2] = {{0}};
        domains[0].encoding = domains[1].encoding = UTF16_CODESET;
        domains[0].text.utf_chars = generic;
        domains[0].char_length = sizeof(generic) / sizeof(*generic) - 1;
        domains[1].text.utf_chars = basic;
        domains[1].char_length = sizeof(basic) / sizeof(*basic) - 1;
        IMAuxDrawCallbackStruct aux = {"jp.co.justsystem.atokx3.GenericAux", 0, 5, values, 0, NULL};
        IMInputEvent event = {0};
        event.aux.type = IM_EventAuxSet;
        event.aux.aux = &aux;
        if (!strcmp(step, "basic")) {
            /* Same identity used by --aux-identity. */
        } else if (!strcmp(step, "generic")) {
            values[4] = 0;
        } else if (!strcmp(step, "list")) {
            values[0] = 7; values[1] = 2; values[2] = 2;
            values[4] = 2; values[5] = values[6] = 0x11006;
            aux.count_integer_values = 7;
            aux.count_string_values = 2; aux.string_values = domains;
        } else if (!strcmp(step, "negotiate0") || !strcmp(step, "negotiate1")) {
            values[0] = 7; values[2] = (int)0xff200000u;
            values[3] = 42; values[4] = 0; values[5] = 0x11006;
            values[6] = !strcmp(step, "negotiate1");
            aux.count_integer_values = 7;
            event.auxget.type = IM_EventAuxGet;
            event.auxget.fromaux = &aux;
            event.auxget.toaux = NULL;
        } else {
            fprintf(stderr, "unsupported handshake step: %s\n", step);
            _Exit(7);
        }
        printf("send_aux_handshake step=%s\n", step);
        methods->if_SendEvent(session, &event);
        if (event.auxget.type == IM_EventAuxGet && event.auxget.toaux) {
            IMAuxDrawCallbackStruct *reply = event.auxget.toaux;
            printf("aux_handshake_reply integers=%d strings=%d values=", reply->count_integer_values, reply->count_string_values);
            for (int i = 0; reply->integer_values && i < reply->count_integer_values && i < 12; ++i)
                printf("%s%#x", i ? "," : "", (unsigned)reply->integer_values[i]);
            putchar('\n');
            for (int i = 0; reply->string_values && i < reply->count_string_values && i < 2; ++i)
                log_text("aux_handshake_string", &reply->string_values[i]);
        }
        session->If->m->iml_delete(session);
    }
    free(copy);
}

/* Property diagnostic: the key is deliberately supplied by the external schema.
 * This does not expose arbitrary commands in the production worker. */
static void property_probe(if_methods_t *methods, iml_session session)
{
    const char *section = getenv("PROBE_PROPERTY_SECTION");
    const char *key = getenv("PROBE_PROPERTY_KEY");
    const char *value = getenv("PROBE_PROPERTY_VALUE");
    if (!section || !key) { fputs("property section/key required\n", stderr); _Exit(7); }
    UTFCHAR texts[3][1024] = {{0}};
    const char *inputs[3] = {section, key, value ? value : ""};
    IMText strings[3] = {{0}};
    for (int i = 0; i < 3; ++i) {
        char *in = (char *)inputs[i], *out = (char *)texts[i];
        size_t left = strlen(in), space = sizeof(texts[i]) - 2;
        iconv_t cd = iconv_open("UTF-16LE", "UTF-8");
        if (cd == (iconv_t)-1 || iconv(cd, &in, &left, &out, &space) == (size_t)-1) _Exit(7);
        iconv_close(cd);
        strings[i].encoding = UTF16_CODESET;
        strings[i].text.utf_chars = texts[i];
        strings[i].char_length = (sizeof(texts[i]) - 2 - space) / 2;
    }
    int identity[] = {5, 0, 1, 0, 4};
    IMAuxDrawCallbackStruct aux = {"jp.co.justsystem.atokx3.GenericAux", 0, 5, identity, 0, NULL};
    IMInputEvent event = {0};
    event.aux.type = IM_EventAuxSet; event.aux.aux = &aux;
    methods->if_SendEvent(session, &event);
    session->If->m->iml_delete(session);
    int commands[4] = {0x4200003, 0x4200004, 0x420000a, 0x4200003};
    for (int step = 0; step < 4; ++step) {
        if (!value && step) break;
        int count = step == 1 ? 3 : 2;
        int ints[] = {5, count, commands[step], step + 1, 1};
        if (step == 2) { ints[0] = 4; ints[1] = 0; ints[3] = 0; count = 0; }
        aux.aux_name = "jp.co.justsystem.atokx3.PropertyAux"; aux.aux_index = 4;
        aux.integer_values = ints; aux.count_integer_values = ints[0];
        aux.count_string_values = count; aux.string_values = count ? strings : NULL;
        event.auxget.type = IM_EventAuxGet; event.auxget.fromaux = &aux; event.auxget.toaux = NULL;
        printf("property_request step=%d command=%#x\n", step, commands[step]);
        methods->if_SendEvent(session, &event);
        IMAuxDrawCallbackStruct *reply = event.auxget.toaux;
        if (!reply) { fputs("property reply missing\n", stderr); _Exit(8); }
        if (reply->count_integer_values < 0 || reply->count_integer_values > 16 ||
            reply->count_string_values < 0 || reply->count_string_values > 3 ||
            (reply->count_integer_values && !reply->integer_values) ||
            (reply->count_string_values && !reply->string_values)) _Exit(8);
        printf("property_reply integers=%d strings=%d values=", reply->count_integer_values, reply->count_string_values);
        for (int i = 0; i < reply->count_integer_values; ++i)
            printf("%s%#x", i ? "," : "", (unsigned)reply->integer_values[i]);
        putchar('\n');
        for (int i = 0; i < reply->count_string_values; ++i) log_text("property_string", &reply->string_values[i]);
        if (reply->count_integer_values < 6 || !reply->integer_values ||
            (unsigned)reply->integer_values[2] != (unsigned)commands[step] + 0x100000u ||
            reply->integer_values[4] != 1 || reply->integer_values[5] != 0) {
            fputs("unexpected property response; refusing next operation\n", stderr);
            _Exit(8);
        }
        session->If->m->iml_delete(session);
    }
}

static void adapter_snapshot(const char *name, iml_session session)
{
    atok_adapter *a = adapter_for(session);
    printf("adapter_snapshot name=%s focused=%d visible=%d total=%d ordinal=%d\n",
           name, a->focused, a->visible, a->total, a->ordinal);
    IMText text = {0};
    text.encoding = UTF16_CODESET;
    text.char_length = a->preedit.length;
    text.text.utf_chars = a->preedit.data;
    log_text("adapter_preedit", &text);
}
static void two_session_probe(if_methods_t *methods, iml_session a)
{
    if (!getenv("PROBE_AUX_VISIBLE_ONLY")) {
        fputs("convert-two requires --aux-visible-only\n", stderr);
        _Exit(9);
    }
    iml_session_t b = {0};
    b.If = a->If; b.desktop = a->desktop;
    IMArg locale = {SC_CLIENT_LOCALE, "ja_JP.UTF-8"};
    if (!methods->if_CreateSC(&b, &locale, 1)) _Exit(9);
    a->next = &b;
    a->desktop->session_count = 2;
    b.status_cache.text = new_cache(DEFAULTStatusCacheSize);
    b.PreEditTextInfo.text = new_cache(DEFAULTPreEditTextBufferSize);
    b.PreEditTextBufferSize = DEFAULTPreEditTextBufferSize;
    b.PreEditAttrBufferSize = DEFAULTPreEditAttrBufferSize;
    printf("adapter_session name=A address=%p\n", (void *)a);
    printf("adapter_session name=B address=%p\n", (void *)&b);
    send_sequence(methods, a, "TYPE:kanji,SPACE,SPACE,AUXSELECT3,UNFOCUS");
    send_sequence(methods, &b, "FOCUS");
    IMArg trigger = {SC_TRIGGER_ON_NOTIFY, NULL};
    methods->if_SetSCValues(&b, &trigger, 1);
    register_basic_aux(methods, &b);
    send_sequence(methods, &b, "TYPE:hashi,SPACE,SPACE,AUXSELECT3");
    adapter_snapshot("A-held", a);
    adapter_snapshot("B-active", &b);
    send_sequence(methods, &b, "UNFOCUS");
    send_sequence(methods, a, "FOCUS");
    /* Desktop-level BasicAux ownership is deliberately handed back explicitly. */
    register_basic_aux(methods, a);
    adapter_snapshot("A-restored", a);
    send_sequence(methods, a, "ENTER,UNFOCUS");
    send_sequence(methods, &b, "FOCUS");
    register_basic_aux(methods, &b);
    adapter_snapshot("B-restored", &b);
    send_sequence(methods, &b, "ENTER,UNFOCUS");
    adapter_snapshot("A-final", a);
    adapter_snapshot("B-final", &b);
    register_basic_aux(methods, a);
    printf("DestroySC second result=%d\n", methods->if_DestroySC(&b));
    b.If->m->iml_delete(&b);
    b.If->m->iml_delete2(&b);
    adapter_remove(&b);
    a->next = NULL;
    a->desktop->session_count = 1;
}

/* Best-effort diagnostics, not a production crash handler. */
static void crash_handler(int sig, siginfo_t *info, void *opaque)
{
    ucontext_t *uc = opaque;
    void *pc = (void *)uc->uc_mcontext.gregs[REG_EIP];
    Dl_info location = {0};
    dladdr(pc, &location);
    fprintf(stderr, "signal=%d address=%p pc=%p library=%s offset=%#lx symbol=%s\n",
            sig, info->si_addr, pc, location.dli_fname ? location.dli_fname : "?",
            (unsigned long)pc - (unsigned long)location.dli_fbase,
            location.dli_sname ? location.dli_sname : "?");
    void *frames[32];
    int n = backtrace(frames, 32);
    backtrace_symbols_fd(frames, n, 2);
    _Exit(128 + sig);
}

/* Local-only diagnostic backend; not an implementation of namespace policy. */
static void *context_create(const char *le, int type, void *owner)
{
    printf("fopc_create le=%s type=%d owner=%p\n", le, type, owner);
    return calloc(1, 1);
}
static void context_free(void *ctx) { free(ctx); }
static int local_open(void *ctx, const char *path, int flags, ...)
{
    (void)ctx;
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    int fd = open(path, flags, mode);
    printf("fop_open path=%s flags=%x fd=%d errno=%d\n", path, flags, fd, fd < 0 ? errno : 0);
    return fd;
}
#define LOCAL(ret, name, params, call) \
    static ret local_##name params { (void)ctx; return name call; }
LOCAL(int, close, (void *ctx, int fd), (fd))
LOCAL(int, creat, (void *ctx, const char *p, mode_t m), (p, m))
LOCAL(int, ftruncate, (void *ctx, int fd, off_t n), (fd, n))
LOCAL(off_t, lseek, (void *ctx, int fd, off_t n, int w), (fd, n, w))
LOCAL(ssize_t, read, (void *ctx, int fd, void *b, size_t n), (fd, b, n))
LOCAL(int, truncate, (void *ctx, const char *p, off_t n), (p, n))
LOCAL(ssize_t, write, (void *ctx, int fd, const void *b, size_t n), (fd, b, n))
LOCAL(int, link, (void *ctx, const char *a, const char *b), (a, b))
LOCAL(int, readlink, (void *ctx, const char *p, char *b, size_t n), (p, b, n))
LOCAL(int, rename, (void *ctx, const char *a, const char *b), (a, b))
LOCAL(int, symlink, (void *ctx, const char *a, const char *b), (a, b))
LOCAL(int, unlink, (void *ctx, const char *p), (p))
LOCAL(int, chmod, (void *ctx, const char *p, mode_t m), (p, m))
LOCAL(int, chown, (void *ctx, const char *p, uid_t u, gid_t g), (p, u, g))
LOCAL(int, fchmod, (void *ctx, int fd, mode_t m), (fd, m))
LOCAL(int, fchown, (void *ctx, int fd, uid_t u, gid_t g), (fd, u, g))
LOCAL(int, utime, (void *ctx, const char *p, const struct utimbuf *t), (p, t))
LOCAL(int, utimes, (void *ctx, const char *p, const struct timeval *t), (p, t))
LOCAL(int, fstat, (void *ctx, int fd, struct stat *s), (fd, s))
LOCAL(int, lstat, (void *ctx, const char *p, struct stat *s), (p, s))
LOCAL(int, stat, (void *ctx, const char *p, struct stat *s), (p, s))
LOCAL(int, access, (void *ctx, const char *p, int m), (p, m))
LOCAL(int, closedir, (void *ctx, DIR *d), (d))
LOCAL(DIR *, opendir, (void *ctx, const char *p), (p))
LOCAL(struct dirent *, readdir, (void *ctx, DIR *d), (d))
LOCAL(long, telldir, (void *ctx, DIR *d), (d))
LOCAL(int, mkdir, (void *ctx, const char *p, mode_t m), (p, m))
LOCAL(int, rmdir, (void *ctx, const char *p), (p))
static void local_rewinddir(void *ctx, DIR *d) { (void)ctx; rewinddir(d); }
static void local_seekdir(void *ctx, DIR *d, long n) { (void)ctx; seekdir(d, n); }
static int local_fcntl(void *ctx, int fd, int cmd, ...)
{
    (void)ctx;
    if (cmd == F_GETFD || cmd == F_GETFL) return fcntl(fd, cmd);
    va_list ap;
    va_start(ap, cmd);
    unsigned long arg = va_arg(ap, unsigned long);
    va_end(ap);
    return fcntl(fd, cmd, arg);
}
static void *get_file_function(const char *name)
{
    printf("nsc_get_function name=%s\n", name);
    static iml_fop_basic_fopset_t table = {
        local_close, local_creat, local_ftruncate, local_lseek, local_open,
        local_read, local_truncate, local_write, local_link, local_readlink,
        local_rename, local_symlink, local_unlink, local_chmod, local_chown,
        local_fchmod, local_fchown, NULL, local_utime, local_utimes,
        local_fstat, local_lstat, local_stat, local_access, local_closedir,
        local_opendir, local_readdir, local_rewinddir, local_seekdir,
        local_telldir, local_mkdir, local_rmdir, local_fcntl
    };
    if (!strcmp(name, "_fopc_create")) return context_create;
    if (!strcmp(name, "_fopc_free")) return context_free;
    if (!strcmp(name, "_fop_basicfopset")) return &table;
    fprintf(stderr, "unsupported file function: %s\n", name);
    exit(6);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s LE.so lazy|now [open|close|desktop|session|convert|convert-basic|convert-select|convert-cycle]\n", argv[0]);
        return 2;
    }
    setbuf(stdout, NULL);
    struct sigaction action = {0};
    action.sa_sigaction = crash_handler;
    action.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &action, NULL);
    printf("ABI pointer=%zu IMArg=%zu iml_if=%zu desktop=%zu methods=%zu\n",
           sizeof(void *), sizeof(IMArg), sizeof(iml_if_t),
           sizeof(iml_desktop_t), sizeof(iml_methods_t));
    printf("ABI offsets m=%zu nsc_get_function=%zu m_wrapper=%zu\n",
           offsetof(iml_if_t, m), offsetof(iml_if_t, nsc_get_function),
           offsetof(iml_if_t, m_wrapper));
    void *module = dlopen(argv[1], !strcmp(argv[2], "now") ? RTLD_NOW : RTLD_LAZY);
    if (!module) {
        fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return 3;
    }
    puts("dlopen OK");
    le_module = module;
    void (*get_info)(IMArgList, int) = dlsym(module, "if_GetIfInfo");
    if (!get_info) {
        fprintf(stderr, "dlsym failed: %s\n", dlerror());
        return 4;
    }
    IMArg args[] = {
        {IF_VERSION, NULL}, {IF_METHOD_TABLE, NULL}, {IF_LE_NAME, NULL},
        {IF_SUPPORTED_LOCALES, NULL}, {IF_SUPPORTED_OBJECTS, NULL},
        {IF_NEED_THREAD_LOCK, NULL}, {IF_SUPPORTED_KEYRELEASE, NULL}
    };
    get_info(args, sizeof(args) / sizeof(args[0]));
    for (size_t i = 0; i < sizeof(args) / sizeof(args[0]); ++i)
        printf("GetIfInfo attribute=%d value=%p\n", args[i].id, args[i].value);
    printf("version=%s\n", (char *)args[0].value);
    if_methods_t *methods = (if_methods_t *)args[1].value;
    if (!methods) return 5;
    puts("method table OK");
    if (argc > 3) {
        iml_methods_t callbacks = _iml_methods;
        iml_methods_wrapper_t wrappers = _iml_methods_wrapper;
        callbacks.iml_add_listener = add_listener;
        callbacks.iml_delete_listener = delete_listener;
        callbacks.iml_getvalue = get_value;
        callbacks.iml_setvalue = set_value;
        iml_if_t interface = {0};
        interface.if_name = "atokx3";
        interface.if_version = args[0].value;
        interface.locale = "ja_JP.UTF-8";
        interface.ifpath_name = "/usr/lib/iiim/le/atokx3";
        interface.m = &callbacks;
        interface.m_wrapper = &wrappers;
        interface.ifm = methods;
        interface.lename = (IMLEName *)args[2].value;
        interface.locale_list = (IMLocale *)args[3].value;
        interface.object_list = (IMObjectDescriptorStruct *)args[4].value;
        interface.dl_module = module;
        interface.nsc_get_function = get_file_function;
        puts("calling OpenIF (reference IML callbacks, local diagnostic backend)");
        Bool ok = methods->if_OpenIF(&interface);
        printf("OpenIF result=%d\n", ok);
        int converting = !strncmp(argv[3], "convert", 7) || !strcmp(argv[3], "property");
        if (ok && (!strcmp(argv[3], "desktop") || !strcmp(argv[3], "session") || converting)) {
            iml_desktop_t desktop = {0};
            desktop.If = &interface;
            desktop.user_name = "probe";
            desktop.host_name = "localhost";
            desktop.display_id = "cli";
            desktop.client_group = "probe";
            interface.desktop_list = &desktop;
            interface.desktop_count = 1;
            IMArg user_args[] = {
                {UI_USER_NAME, "probe"}, {UI_HOST_NAME, "localhost"},
                {UI_DISPLAY_ID, "cli"}, {UI_PROTOCOL_TYPE, UI_PROTOCOL_TYPE_IIIMP},
                {UI_CLIENT_TYPE, UI_CLIENT_TYPE_UNKNOWN}, {UI_OS_NAME, "Linux"},
                {UI_OS_ARCH, "i386"}, {UI_OS_VERSION, "probe"},
                {UI_CLIENT_GROUP, "probe"}
            };
            puts("calling OpenDesktop");
            Bool opened = methods->if_OpenDesktop(&desktop, user_args,
                              sizeof(user_args) / sizeof(user_args[0]));
            printf("OpenDesktop result=%d specific_data=%p\n", opened, desktop.specific_data);
            if (opened && (!strcmp(argv[3], "session") || converting)) {
                iml_session_t session = {0};
                session.If = &interface;
                session.desktop = &desktop;
                IMArg sc_args[] = {{SC_CLIENT_LOCALE, "ja_JP.UTF-8"}};
                puts("calling CreateSC");
                Bool created = methods->if_CreateSC(&session, sc_args, 1);
                printf("CreateSC result=%d specific_data=%p\n", created, session.specific_data);
                if (created) {
                    desktop.session_list = &session;
                    desktop.session_count = 1;
                    if (converting) {
                        session.status_cache.text = new_cache(DEFAULTStatusCacheSize);
                        session.PreEditTextInfo.text = new_cache(DEFAULTPreEditTextBufferSize);
                        session.PreEditTextBufferSize = DEFAULTPreEditTextBufferSize;
                        session.PreEditAttrBufferSize = DEFAULTPreEditAttrBufferSize;
                        puts("calling SetSCFocus");
                        atok_adapter_focus(adapter_for(&session), 1);
                        methods->if_SetSCFocus(&session);
                        IMArg trigger = {SC_TRIGGER_ON_NOTIFY, NULL};
                        printf("TriggerOn result=%d\n", methods->if_SetSCValues(&session, &trigger, 1));
                        if (getenv("PROBE_AUX_IDENTITY")) register_basic_aux(methods, &session);
                        send_aux_handshake(methods, &session);
                        if (!strcmp(argv[3], "property")) {
                            property_probe(methods, &session);
                        } else if (!strcmp(argv[3], "convert-two")) {
                            two_session_probe(methods, &session);
                        } else {
                            const char *input = getenv("PROBE_WORD");
                            if (!input) input = "nihongo";
                            for (const char *p = input; *p; ++p)
                                send_key(methods, &session, *p - 'a' + IM_VK_A, *p);
                            const char *sequence = getenv("PROBE_KEYS");
                            if (sequence) send_sequence(methods, &session, sequence);
                            else {
                                send_key(methods, &session, IM_VK_SPACE, ' ');
                                if (strcmp(argv[3], "convert-basic"))
                                    send_key(methods, &session, IM_VK_SPACE, ' ');
                                if (!strcmp(argv[3], "convert-select"))
                                    send_key(methods, &session, IM_VK_UP, 0);
                                if (!strcmp(argv[3], "convert-cycle"))
                                    send_key(methods, &session, IM_VK_SPACE, ' ');
                                send_key(methods, &session, IM_VK_ENTER, '\n');
                            }
                        }
                        abort_checkpoint("after-keys");
                        atok_adapter_focus(adapter_for(&session), 0);
                        methods->if_UnsetSCFocus(&session);
                    }
                    printf("DestroySC result=%d\n", methods->if_DestroySC(&session));
                    callbacks.iml_delete(&session);
                    callbacks.iml_delete2(&session);
                    adapter_remove(&session);
                    desktop.session_list = NULL;
                    desktop.session_count = 0;
                }
            }
            if (opened) printf("CloseDesktop result=%d\n", methods->if_CloseDesktop(&desktop));
            abort_checkpoint("after-desktop-close");
        }
        if (ok && (!strcmp(argv[3], "close") || getenv("PROBE_EXIT_STYLE")))
            printf("CloseIF result=%d\n", methods->if_CloseIF(&interface));
        if (getenv("PROBE_EXIT_STYLE") && !strcmp(getenv("PROBE_EXIT_STYLE"), "quick")) {
            puts("explicit lifecycle finished; _Exit(0) skips ELF/C++ destructors");
            _Exit(0);
        }
    }
    /* Avoid teardown assumptions until the lifecycle has been investigated. */
    return 0;
}
