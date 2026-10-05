#include "atok_adapter.h"
#include <stdlib.h>
#include <string.h>

#define MAX_TEXT 32768u
static void clear(atok_text *text)
{
    free(text->data);
    *text = (atok_text){0};
}
static int copy_text(atok_text *out, const IMText *in)
{
    if (!in || in->encoding != UTF16_CODESET || in->char_length > MAX_TEXT ||
        (in->char_length && !in->text.utf_chars)) return -1;
    size_t n = in->char_length;
    UTFCHAR *data = calloc(n + 1, sizeof(*data));
    if (!data) return -1;
    if (n) memcpy(data, in->text.utf_chars, n * sizeof(*data));
    *out = (atok_text){data, n};
    return 1;
}
void atok_adapter_init(atok_adapter *a, atok_output_fn output, void *user)
{
    *a = (atok_adapter){.output = output, .user = user};
}
void atok_adapter_destroy(atok_adapter *a)
{
    clear(&a->preedit);
    free(a->preedit_feedback);
    for (int i = 0; i < 9; ++i) clear(&a->candidates[i]);
    *a = (atok_adapter){0};
}
void atok_adapter_focus(atok_adapter *a, int focused)
{
    a->focused = !!focused;
    if (!focused) a->visible = 0; /* Preserve composition; focus is not reset. */
}
static int preedit(atok_adapter *a, const IMPreeditDrawCallbackStruct *d)
{
    if (!d || d->chg_first < 0 || d->chg_length < 0 || d->caret < 0) return -1;
    size_t first = d->chg_first, removed = d->chg_length;
    if (first > a->preedit.length || removed > a->preedit.length - first) return -1;
    atok_text inserted = {0};
    if (d->text && copy_text(&inserted, d->text) < 0) return -1;
    size_t n = a->preedit.length - removed + inserted.length;
    if (n > MAX_TEXT || (size_t)d->caret > n) { clear(&inserted); return -1; }
    UTFCHAR *data = calloc(n + 1, sizeof(*data));
    uint32_t *feedback = calloc(n + 1, sizeof(*feedback));
    if (!data || !feedback) { free(data); free(feedback); clear(&inserted); return -1; }
    if (first) memcpy(feedback, a->preedit_feedback, first * sizeof(*feedback));
    for (size_t i=0;i<inserted.length;++i) {
        if (!d->text->feedback) continue;
        const IMFeedbackList *list=&d->text->feedback[i];
        if (list->count_feedbacks>16 || (list->count_feedbacks && !list->feedbacks)) {
            free(data); free(feedback); clear(&inserted); return -1;
        }
        for (unsigned j=0;j<list->count_feedbacks;++j)
            if (list->feedbacks[j].type==IM_DECORATION_FEEDBACK)
                feedback[first+i]|=(unsigned)list->feedbacks[j].value & (IMReverse|IMUnderline);
    }
    if (first) memcpy(data, a->preedit.data, first * sizeof(*data));
    if (inserted.length) memcpy(data + first, inserted.data, inserted.length * sizeof(*data));
    size_t tail = a->preedit.length - first - removed;
    if (tail) memcpy(feedback+first+inserted.length, a->preedit_feedback+first+removed, tail*sizeof(*feedback));
    if (tail) memcpy(data + first + inserted.length, a->preedit.data + first + removed, tail * sizeof(*data));
    clear(&inserted);
    clear(&a->preedit);
    free(a->preedit_feedback); a->preedit_feedback=feedback;
    a->preedit = (atok_text){data, n};
    a->caret = d->caret;
    return 1;
}
static int aux_draw(atok_adapter *a, const IMAuxDrawCallbackStruct *d)
{
    if (!d || !d->aux_name) return -1;
    if (strcmp(d->aux_name, "jp.co.justsystem.atokx3.BasicAux")) return 0;
    if (d->count_integer_values < 4 || !d->integer_values) return -1;
    const int *v = d->integer_values;
    unsigned command = (unsigned)v[2];
    if (command < 0x81101001u || command > 0x81101004u) return 0;
    if (v[0] != d->count_integer_values || v[1] != d->count_string_values) return -1;
    if (command == 0x81101001u || command == 0x81101002u) {
        if (v[0] != 4 || v[1] != 0) return -1;
        a->visible = command == 0x81101001u && a->focused;
        return 1;
    }
    if (command == 0x81101004u) {
        if (v[0] != 6 || v[1] != 0 || v[4] < 1 || v[4] > a->total ||
            v[5] < 1 || v[5] > a->page_count || v[4] - v[5] != a->page_start) return -1;
        a->ordinal = v[4]; a->page_ordinal = v[5];
        return 1;
    }
    /* The tested ATOK X3 page layout: nine candidates, nine comments, suffix. */
    if (v[0] != 43 || v[1] != 19 || !d->string_values ||
        v[4] < 1 || v[4] > 65535 || v[5] < 1 || v[5] > v[4] ||
        v[6] < 1 || v[6] > 9 || v[7] < 1 || v[7] > v[6] ||
        v[5] < v[7] || v[5] - v[7] > v[4] - v[6]) return -1;
    atok_text next[9] = {{0}};
    for (int i = 0; i < v[6]; ++i) {
        if (copy_text(&next[i], &d->string_values[i]) < 0) {
            for (int j = 0; j < 9; ++j) clear(&next[j]);
            return -1; /* Do not partially overwrite the previous page. */
        }
    }
    for (int i = 0; i < 9; ++i) { clear(&a->candidates[i]); a->candidates[i] = next[i]; }
    a->total = v[4]; a->ordinal = v[5]; a->page_count = v[6];
    a->page_ordinal = v[7]; a->page_start = v[5] - v[7];
    return 1; /* Page data alone never opens the UI. */
}
int atok_adapter_instruction(atok_adapter *a, unsigned op, const void *operand)
{
    op &= ~IMM_CB_RESULT_REQUIRED;
    switch (op) {
    case IMM_AUX_DRAW_2: return aux_draw(a, operand);
    case IMM_PREEDIT_DRAW: return preedit(a, operand);
    case IMM_PREEDIT_DONE:
        clear(&a->preedit); free(a->preedit_feedback); a->preedit_feedback=NULL; a->caret = 0; return 1;
    case IMM_COMMIT: {
        atok_text check = {0};
        if (copy_text(&check, operand) < 0) return -1;
        clear(&check);
        if (a->output) a->output(a->user, ATOK_COMMIT, operand);
        return 1; /* Never derive a commit from the candidate cache. */
    }
    case IMM_KEYPRESS:
        if (!operand) return -1;
        if (a->output) a->output(a->user, ATOK_FORWARD_KEY, operand);
        return 1;
    default: return 0;
    }
}
static void request(atok_request *r, int identity, int action, int ordinal)
{
    memset(r, 0, sizeof(*r));
    r->values[0] = identity ? 5 : 6;
    r->values[2] = identity ? 1 : (int)0x81001001u;
    r->values[4] = identity ? 1 : action;
    r->values[5] = ordinal;
    r->aux = (IMAuxDrawCallbackStruct){
        identity ? "jp.co.justsystem.atokx3.GenericAux" : "jp.co.justsystem.atokx3.BasicAux",
        identity ? 0 : 1, r->values[0], r->values, 0, NULL};
    r->event.aux.type = IM_EventAuxSet;
    r->event.aux.aux = &r->aux;
}
void atok_adapter_identity(atok_request *r) { request(r, 1, 0, 0); }
int atok_adapter_lookup(const atok_adapter *a, int action, int ordinal, atok_request *r)
{
    if (!a->focused || !a->visible || !a->page_count) return -1;
    if (action == 1 || action == 2) {
        if (ordinal < 1 || ordinal > a->total) return -1;
    } else if (action >= 4 && action <= 7) {
        if (ordinal != 0) return -1;
    } else return -1;
    request(r, 0, action, ordinal);
    return 1;
}
