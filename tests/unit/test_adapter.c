#include "atok_adapter.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct { int commits, keys; UTFCHAR last; } sink;
static void output(void *user, atok_output_kind kind, const void *data)
{
    sink *s = user;
    if (kind == ATOK_COMMIT) {
        const IMText *text = data;
        ++s->commits;
        s->last = text->char_length ? text->text.utf_chars[0] : 0;
    } else ++s->keys;
}
static IMText text(UTFCHAR *data, unsigned length)
{
    IMText t = {0};
    t.encoding = UTF16_CODESET; t.text.utf_chars = data; t.char_length = length;
    return t;
}
int main(void)
{
    atok_adapter a, b;
    sink sa = {0}, sb = {0};
    atok_adapter_init(&a, output, &sa); atok_adapter_init(&b, output, &sb);
    atok_adapter_focus(&a, 1); atok_adapter_focus(&b, 1);
    UTFCHAR ac[] = {0x6f22, 0x5b57}, bc[] = {0x7bb8};
    IMText strings[19] = {{0}};
    strings[0] = text(ac, 2);
    int v[43] = {43, 19, (int)0x81101003u, 0, 1, 1, 1, 1};
    IMAuxDrawCallbackStruct draw = {"jp.co.justsystem.atokx3.BasicAux", 1, 43, v, 19, strings};
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == 1);
    strings[0] = text(bc, 1);
    assert(atok_adapter_instruction(&b, IMM_AUX_DRAW_2, &draw) == 1);
    ac[0] = 0; bc[0] = 0; /* Source can be released/reused by the LE. */
    assert(a.candidates[0].data[0] == 0x6f22 && b.candidates[0].data[0] == 0x7bb8);
    atok_request request;
    assert(atok_adapter_lookup(&a, 1, 1, &request) == -1); /* Cache != show. */
    int show[] = {4, 0, (int)0x81101001u, 0};
    draw = (IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux", 1, 4, show, 0, NULL};
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == 1);
    assert(atok_adapter_lookup(&a, 2, 1, &request) == 1);
    assert(request.event.aux.aux == &request.aux && request.aux.integer_values == request.values);
    assert(request.values[2] == (int)0x81001001u && request.values[4] == 2);
    assert(atok_adapter_lookup(&a, 2, 2, &request) == -1);
    assert(atok_adapter_lookup(&a, 3, 0, &request) == -1);
    assert(atok_adapter_lookup(&b, 2, 1, &request) == -1);
    assert(sa.commits == 0 && sb.commits == 0); /* Selection never fabricates text. */
    atok_adapter_focus(&a, 0);
    assert(!a.visible && a.candidates[0].data[0] == 0x6f22);
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == 1 && !a.visible);
    atok_adapter_focus(&a, 1);
    assert(!a.visible); /* Refocus needs a fresh show. */
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == 1 && a.visible);
    show[0] = 3;
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == -1 && a.visible);
    show[0] = 4;
    strings[0] = text(ac, 2); strings[0].text.utf_chars = NULL;
    draw = (IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux", 1, 43, v, 19, strings};
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == -1);
    assert(a.candidates[0].data[0] == 0x6f22); /* Atomic failed page update. */
    v[6] = 10;
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == -1);
    UTFCHAR word[] = {'a', 'b'}, replacement[] = {'c'};
    IMText input = text(word, 2), replace = text(replacement, 1);
    IMFeedback decorations[]={{IM_DECORATION_FEEDBACK,IMReverse},{IM_DECORATION_FEEDBACK,IMUnderline}};
    IMFeedbackList feedback[]={{1,&decorations[0]},{1,&decorations[1]}};
    input.feedback=feedback;
    IMPreeditDrawCallbackStruct delta = {0};
    delta.text = &input; delta.caret = 2;
    assert(atok_adapter_instruction(&a, IMM_PREEDIT_DRAW, &delta) == 1);
    assert(a.preedit_feedback[0]==IMReverse && a.preedit_feedback[1]==IMUnderline);
    decorations[0].value=0; /* Adapter owns the attributes, not just the text. */
    delta.text = &replace; delta.chg_first = 1; delta.chg_length = 1; delta.caret = 2;
    assert(atok_adapter_instruction(&a, IMM_PREEDIT_DRAW, &delta) == 1);
    assert(a.preedit.length == 2 && a.preedit.data[1] == 'c' && !b.preedit.length);
    assert(a.preedit_feedback[0]==IMReverse && a.preedit_feedback[1]==0);
    delta.chg_first = 9;
    assert(atok_adapter_instruction(&a, IMM_PREEDIT_DRAW, &delta) == -1 && a.preedit.length == 2);
    assert(atok_adapter_instruction(&b, IMM_COMMIT, &replace) == 1);
    assert(sb.commits == 1 && sb.last == 'c' && sa.commits == 0);
    IMKeyEventStruct key = {0};
    assert(atok_adapter_instruction(&a, IMM_KEYPRESS, &key) == 1 && sa.keys == 1 && sb.keys == 0);
    assert(atok_adapter_instruction(&a, IMM_PREEDIT_DONE, NULL) == 1 && !a.preedit.length);
    atok_adapter_identity(&request);
    assert(request.aux.aux_index == 0 && request.values[4] == 1 && request.values[0] == 5);
    atok_adapter_destroy(&a); atok_adapter_destroy(&b);
    puts("PASS adapter: owned text, two-context isolation, validation, preedit deltas, core-only commit");
    return 0;
}
