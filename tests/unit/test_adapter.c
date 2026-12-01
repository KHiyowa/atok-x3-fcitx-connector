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
    {
        /* Focus loss is equivalent to Hide for the retained reverse map when
         * the LE omits its Hide notification. */
        atok_adapter focus_loss;
        atok_adapter_init(&focus_loss, NULL, NULL);
        atok_adapter_focus(&focus_loss, 1);
        UTFCHAR candidate[] = {'x'}, phrase[] = {'a', 'b'};
        IMText page_strings[19] = {{0}};
        page_strings[0] = text(candidate, 1);
        int page_values[43] = {43, 19, (int)0x81101003u, 0, 2, 2, 1, 1};
        IMAuxDrawCallbackStruct page = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 43, page_values, 19, page_strings};
        int show_values[] = {4, 0, (int)0x81101001u, 0};
        IMAuxDrawCallbackStruct show = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, show_values, 0, NULL};
        int hide_values[] = {4, 0, (int)0x81101002u, 0};
        IMAuxDrawCallbackStruct hide = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, hide_values, 0, NULL};
        IMFeedback initial_reverse = {IM_DECORATION_FEEDBACK, IMReverse};
        IMFeedbackList initial_feedback[] = {{1, &initial_reverse}, {0, NULL}};
        IMText initial_text = text(phrase, 2);
        initial_text.feedback = initial_feedback;
        IMPreeditDrawCallbackStruct initial_draw = {.caret = 2, .text = &initial_text};
        IMFeedback moved_reverse = {IM_DECORATION_FEEDBACK, IMReverse};
        IMFeedbackList moved_feedback[] = {{0, NULL}, {1, &moved_reverse}};
        IMText moved_text = text(phrase, 2);
        moved_text.feedback = moved_feedback;
        IMPreeditDrawCallbackStruct moved_draw = {
            .chg_first = 0, .chg_length = 2, .caret = 2, .text = &moved_text};
        IMPreeditDrawCallbackStruct unchanged_draw = {
            .chg_first = 0, .chg_length = 2, .caret = 2, .text = &initial_text};

        assert(atok_adapter_instruction(&focus_loss, IMM_PREEDIT_DRAW, &initial_draw) == 1);
        assert(atok_adapter_instruction(&focus_loss, IMM_AUX_DRAW_2, &page) == 1);
        assert(atok_adapter_instruction(&focus_loss, IMM_AUX_DRAW_2, &show) == 1);
        assert(focus_loss.visible && focus_loss.page_count == 1);
        atok_adapter_focus(&focus_loss, 0); /* no LE Hide */
        assert(!focus_loss.visible && focus_loss.page_count == 1);
        atok_adapter_focus(&focus_loss, 1);
        assert(atok_adapter_instruction(&focus_loss, IMM_PREEDIT_DRAW, &unchanged_draw) == 1);
        assert(focus_loss.page_count == 1);
        assert(atok_adapter_instruction(&focus_loss, IMM_PREEDIT_DRAW, &moved_draw) == 1);
        assert(!focus_loss.page_count);
        atok_adapter_destroy(&focus_loss);

        /* An explicit Hide already records the same map; unchanged decorations
         * preserve the page and a moved reverse range invalidates it. */
        atok_adapter hidden;
        atok_adapter_init(&hidden, NULL, NULL);
        atok_adapter_focus(&hidden, 1);
        assert(atok_adapter_instruction(&hidden, IMM_PREEDIT_DRAW, &initial_draw) == 1);
        assert(atok_adapter_instruction(&hidden, IMM_AUX_DRAW_2, &page) == 1);
        assert(atok_adapter_instruction(&hidden, IMM_AUX_DRAW_2, &show) == 1);
        assert(atok_adapter_instruction(&hidden, IMM_AUX_DRAW_2, &hide) == 1);
        assert(atok_adapter_instruction(&hidden, IMM_PREEDIT_DRAW, &unchanged_draw) == 1);
        assert(hidden.page_count == 1);
        assert(atok_adapter_instruction(&hidden, IMM_PREEDIT_DRAW, &moved_draw) == 1);
        assert(!hidden.page_count);
        atok_adapter_destroy(&hidden);
    }
    {
        atok_adapter moved;
        atok_adapter_init(&moved, NULL, NULL);
        atok_adapter_focus(&moved, 1);

        UTFCHAR candidate[] = {'x'};
        IMText page_strings[19] = {{0}};
        page_strings[0] = text(candidate, 1);
        int page_values[43] = {43, 19, (int)0x81101003u, 0, 2, 2, 1, 1};
        IMAuxDrawCallbackStruct page = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 43, page_values, 19, page_strings};
        int hide_values[] = {4, 0, (int)0x81101002u, 0};
        IMAuxDrawCallbackStruct hide = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, hide_values, 0, NULL};
        int show_values[] = {4, 0, (int)0x81101001u, 0};
        IMAuxDrawCallbackStruct show = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, show_values, 0, NULL};

        UTFCHAR phrase[] = {'a', 'b', 'c'};
        IMFeedback initial_decorations[] = {
            {IM_DECORATION_FEEDBACK, IMReverse},
            {IM_DECORATION_FEEDBACK, IMUnderline},
            {IM_DECORATION_FEEDBACK, IMUnderline}};
        IMFeedbackList initial_feedback[] = {{1, &initial_decorations[0]},
                                             {1, &initial_decorations[1]},
                                             {1, &initial_decorations[2]}};
        IMText initial_text = text(phrase, 3);
        initial_text.feedback = initial_feedback;
        IMPreeditDrawCallbackStruct initial_draw = {
            .caret = 3, .text = &initial_text};

        IMFeedback moved_decorations[] = {
            {IM_DECORATION_FEEDBACK, IMUnderline},
            {IM_DECORATION_FEEDBACK, IMReverse}};
        IMFeedbackList moved_feedback[] = {{1, &moved_decorations[0]},
                                           {1, &moved_decorations[1]}};
        IMText moved_text = text(phrase, 2);
        moved_text.feedback = moved_feedback;
        IMPreeditDrawCallbackStruct moved_draw = {
            .chg_first = 0, .chg_length = 2, .caret = 3, .text = &moved_text};
        IMPreeditDrawCallbackStruct same_draw = {
            .chg_first = 0, .chg_length = 3, .caret = 3, .text = &initial_text};

        assert(atok_adapter_instruction(&moved, IMM_AUX_DRAW_2, &page) == 1);
        assert(atok_adapter_instruction(&moved, IMM_AUX_DRAW_2, &show) == 1);
        assert(atok_adapter_instruction(&moved, IMM_PREEDIT_DRAW, &initial_draw) == 1);
        assert(moved.visible && moved.total == 2 && moved.page_count == 1);
        assert(atok_adapter_instruction(&moved, IMM_AUX_DRAW_2, &hide) == 1);
        assert(!moved.visible && moved.total == 2 && moved.page_count == 1);
        /* HIDE alone retains the page for deferred hidden-detail/refocus use. */
        assert(atok_adapter_instruction(&moved, IMM_PREEDIT_DRAW, &same_draw) == 1);
        assert(!moved.visible && moved.total == 2 && moved.page_count == 1);
        assert(atok_adapter_instruction(&moved, IMM_PREEDIT_DRAW, &moved_draw) == 1);
        assert(!moved.visible && !moved.page_count && !moved.total);
        int ordinal_values[] = {6, 0, (int)0x81101004u, 0, 2, 1};
        IMAuxDrawCallbackStruct ordinal = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 6, ordinal_values, 0, NULL};
        assert(atok_adapter_instruction(&moved, IMM_AUX_DRAW_2, &ordinal) == 1);
        assert(!moved.page_count && !moved.total && !moved.ordinal &&
               !moved.page_ordinal && !moved.page_start);
        atok_adapter_destroy(&moved);
    }
    {
        atok_adapter replaced;
        atok_adapter_init(&replaced, NULL, NULL);
        atok_adapter_focus(&replaced, 1);

        UTFCHAR candidate[] = {'x'};
        IMText page_strings[19] = {{0}};
        page_strings[0] = text(candidate, 1);
        int page_values[43] = {43, 19, (int)0x81101003u, 0, 2, 2, 1, 1};
        IMAuxDrawCallbackStruct page = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 43, page_values, 19, page_strings};
        int show_values[] = {4, 0, (int)0x81101001u, 0};
        IMAuxDrawCallbackStruct show = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, show_values, 0, NULL};
        int hide_values[] = {4, 0, (int)0x81101002u, 0};
        IMAuxDrawCallbackStruct hide = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, hide_values, 0, NULL};

        UTFCHAR phrase[] = {'a', 'b'};
        IMFeedback initial_decorations[] = {
            {IM_DECORATION_FEEDBACK, IMReverse},
            {IM_DECORATION_FEEDBACK, IMUnderline}};
        IMFeedbackList initial_feedback[] = {{1, &initial_decorations[0]},
                                             {1, &initial_decorations[1]}};
        IMText initial_text = text(phrase, 2);
        initial_text.feedback = initial_feedback;
        IMPreeditDrawCallbackStruct initial_draw = {
            .caret = 2, .text = &initial_text};

        UTFCHAR replacement[] = {'d'};
        IMFeedback replacement_decoration = {IM_DECORATION_FEEDBACK, IMReverse};
        IMFeedbackList replacement_feedback = {1, &replacement_decoration};
        IMText replacement_text = text(replacement, 1);
        replacement_text.feedback = &replacement_feedback;
        IMPreeditDrawCallbackStruct replacement_draw = {
            .chg_first = 0, .chg_length = 1, .caret = 2, .text = &replacement_text};

        assert(atok_adapter_instruction(&replaced, IMM_AUX_DRAW_2, &page) == 1);
        assert(atok_adapter_instruction(&replaced, IMM_AUX_DRAW_2, &show) == 1);
        assert(atok_adapter_instruction(&replaced, IMM_PREEDIT_DRAW, &initial_draw) == 1);
        assert(atok_adapter_instruction(&replaced, IMM_AUX_DRAW_2, &hide) == 1);
        assert(replaced.page_count == 1 && replaced.total == 2);
        assert(atok_adapter_instruction(&replaced, IMM_PREEDIT_DRAW, &replacement_draw) == 1);
        assert(!replaced.page_count && !replaced.total);
        atok_adapter_destroy(&replaced);
    }
    {
        /* A page replacement while hidden refreshes the retained page for the
           current converted span; span revocation must keep working after it. */
        atok_adapter navigated;
        atok_adapter_init(&navigated, NULL, NULL);
        atok_adapter_focus(&navigated, 1);

        UTFCHAR candidate[] = {'x'};
        IMText page_strings[19] = {{0}};
        page_strings[0] = text(candidate, 1);
        int first_values[43] = {43, 19, (int)0x81101003u, 0, 2, 2, 1, 1};
        IMAuxDrawCallbackStruct first_page = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 43, first_values, 19, page_strings};
        int next_values[43] = {43, 19, (int)0x81101003u, 0, 3, 3, 1, 1};
        IMAuxDrawCallbackStruct next_page = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 43, next_values, 19, page_strings};
        int show_values[] = {4, 0, (int)0x81101001u, 0};
        IMAuxDrawCallbackStruct show = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, show_values, 0, NULL};
        int hide_values[] = {4, 0, (int)0x81101002u, 0};
        IMAuxDrawCallbackStruct hide = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, hide_values, 0, NULL};

        UTFCHAR phrase[] = {'a', 'b', 'c'};
        IMFeedback initial_decorations[] = {
            {IM_DECORATION_FEEDBACK, IMReverse},
            {IM_DECORATION_FEEDBACK, IMUnderline},
            {IM_DECORATION_FEEDBACK, IMUnderline}};
        IMFeedbackList initial_feedback[] = {{1, &initial_decorations[0]},
                                             {1, &initial_decorations[1]},
                                             {1, &initial_decorations[2]}};
        IMText initial_text = text(phrase, 3);
        initial_text.feedback = initial_feedback;
        IMPreeditDrawCallbackStruct initial_draw = {
            .caret = 3, .text = &initial_text};
        IMPreeditDrawCallbackStruct same_draw = {
            .chg_first = 0, .chg_length = 3, .caret = 3, .text = &initial_text};

        IMFeedback moved_decorations[] = {
            {IM_DECORATION_FEEDBACK, IMUnderline},
            {IM_DECORATION_FEEDBACK, IMReverse},
            {IM_DECORATION_FEEDBACK, IMUnderline}};
        IMFeedbackList moved_feedback[] = {{1, &moved_decorations[0]},
                                           {1, &moved_decorations[1]},
                                           {1, &moved_decorations[2]}};
        IMText moved_text = text(phrase, 3);
        moved_text.feedback = moved_feedback;
        IMPreeditDrawCallbackStruct moved_draw = {
            .chg_first = 0, .chg_length = 3, .caret = 3, .text = &moved_text};

        assert(atok_adapter_instruction(&navigated, IMM_AUX_DRAW_2, &first_page) == 1);
        assert(atok_adapter_instruction(&navigated, IMM_AUX_DRAW_2, &show) == 1);
        assert(atok_adapter_instruction(&navigated, IMM_PREEDIT_DRAW, &initial_draw) == 1);
        assert(atok_adapter_instruction(&navigated, IMM_AUX_DRAW_2, &hide) == 1);
        assert(navigated.page_count == 1 && navigated.total == 2);
        /* The LE refreshes the hidden page (page navigation while hidden). */
        assert(atok_adapter_instruction(&navigated, IMM_AUX_DRAW_2, &next_page) == 1);
        assert(navigated.page_count == 1 && navigated.total == 3);
        /* The same converted span keeps the refreshed page. */
        assert(atok_adapter_instruction(&navigated, IMM_PREEDIT_DRAW, &same_draw) == 1);
        assert(navigated.page_count == 1 && navigated.total == 3);
        /* Moving to a different converted span revokes it. */
        assert(atok_adapter_instruction(&navigated, IMM_PREEDIT_DRAW, &moved_draw) == 1);
        assert(!navigated.page_count && !navigated.total);
        atok_adapter_destroy(&navigated);
    }
    {
        atok_adapter ending;
        sink s = {0};
        atok_adapter_init(&ending, output, &s);
        atok_adapter_focus(&ending, 1);
        UTFCHAR candidate[] = {'x'};
        IMText page_strings[19] = {{0}};
        page_strings[0] = text(candidate, 1);
        int values[43] = {43, 19, (int)0x81101003u, 0, 2, 2, 1, 1};
        IMAuxDrawCallbackStruct page = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 43, values, 19, page_strings};
        int hide[] = {4, 0, (int)0x81101002u, 0};
        IMAuxDrawCallbackStruct hidden = {
            "jp.co.justsystem.atokx3.BasicAux", 1, 4, hide, 0, NULL};
        assert(atok_adapter_instruction(&ending, IMM_AUX_DRAW_2, &page) == 1);
        assert(atok_adapter_instruction(&ending, IMM_AUX_DRAW_2, &hidden) == 1);
        assert(ending.total == 2 && ending.page_count == 1);
        assert(atok_adapter_instruction(&ending, IMM_PREEDIT_DONE, NULL) == 1);
        assert(!ending.total && !ending.ordinal && !ending.page_count &&
               !ending.page_ordinal && !ending.page_start);
        atok_adapter_destroy(&ending);
    }
    atok_adapter a, b;
    sink sa = {0}, sb = {0};
    atok_adapter_init(&a, output, &sa); atok_adapter_init(&b, output, &sb);
    atok_adapter_focus(&a, 1); atok_adapter_focus(&b, 1);
    UTFCHAR ac[] = {0x6f22, 0x5b57}, bc[] = {0x7bb8};
    IMText strings[19] = {{0}};
    UTFCHAR comment[]={'n','o','t','e'};
    strings[9]=text(comment,4);
    strings[0] = text(ac, 2);
    int v[43] = {43, 19, (int)0x81101003u, 0, 1, 1, 1, 1};
    v[10]=(int)0x80010001u; /* Opaque HomonymID can be signed-negative. */
    IMAuxDrawCallbackStruct draw = {"jp.co.justsystem.atokx3.BasicAux", 1, 43, v, 19, strings};
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == 1);
    assert(atok_adapter_has_homonym(&a,0)==1);
    assert(atok_adapter_has_homonym(&a,-1)==0 && atok_adapter_has_homonym(&a,1)==0);
    strings[0] = text(bc, 1);
    assert(atok_adapter_instruction(&b, IMM_AUX_DRAW_2, &draw) == 1);
    v[10]=0;
    ac[0] = 0; bc[0] = 0; /* Source can be released/reused by the LE. */
    assert(a.candidates[0].data[0] == 0x6f22 && b.candidates[0].data[0] == 0x7bb8);
    comment[0]='x';
    assert(a.comments[0].length==4 && a.comments[0].data[0]=='n');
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
    UTFCHAR hword[]={0x6f22,0x5b57}, meaning[]={'m'}, example[]={'e'};
    IMText hstrings[]={text(hword,2),text(meaning,1),text(example,1)};
    int hv[]={7,3,(int)0x88100003u,0,1,2,0x19a0001};
    IMAuxDrawCallbackStruct hd={"jp.co.justsystem.atokx3.BasicAux",1,7,hv,3,hstrings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hd)==1);
    assert(atok_adapter_comment(&a,0)->data[0]=='n'); /* Information != show. */
    int hs[]={4,0,(int)0x88100001u,0};
    IMAuxDrawCallbackStruct hshow={"jp.co.justsystem.atokx3.BasicAux",1,4,hs,0,NULL};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hshow)==1);
    meaning[0]='x';
    const atok_text *note=atok_adapter_comment(&a,0);
    assert(note==&a.comments[0] && note->length==4 && note->data[0]=='n');
    assert(a.homonym_notes[0].length==3 && a.homonym_notes[0].data[0]=='m' &&
           a.homonym_notes[0].data[1]=='\n' && a.homonym_notes[0].data[2]=='e');
    assert(atok_adapter_comment(&b,0)->data[0]=='n'); /* Session isolation. */
    hstrings[2].char_length=32769;
    /* docs/ipc-v1.md: a recognized 0x88100003 with an invalid string shape is
     * optional. It never fails the callback and it revokes the old example
     * cache instead of keeping a partially applied one. */
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hd)==0);
    assert(atok_adapter_comment(&a,0)->data[0]=='n'); /* Annotation is never replaced by detail. */
    assert(!a.homonym_visible&&!a.homonym_count&&!a.homonym_notes[0].data);
    hstrings[2].char_length=1;meaning[0]='m';
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hd)==1); /* The next valid update restores detail. */
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hshow)==1); /* A revoked cache needs a fresh Show. */
    assert(a.homonym_notes[0].data[0]=='m');
    /* Page changes do not end the composition or imply new homonym data. */
    UTFCHAR pageword[]={'q'};
    IMText page_strings[19]={{0}};
    page_strings[0]=text(pageword,1);
    int page_values[43]={43,19,(int)0x81101003u,0,2,2,1,1};
    IMAuxDrawCallbackStruct page={"jp.co.justsystem.atokx3.BasicAux",1,43,page_values,19,page_strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&page)==1);
    assert(atok_adapter_has_homonym(&a,0)==0); /* New page must replace availability. */
    assert(a.homonym_visible && a.homonym_count==1);
    assert(atok_adapter_comment(&a,0)->length==0); /* nonmatching page word */
    page_values[4]=1; page_values[5]=1; page_values[7]=1;
    page_strings[0]=text(hword,2);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&page)==1);
    assert(atok_adapter_comment(&a,0)->length==0); /* Detail never leaks into empty annotations. */
    assert(a.homonym_visible && a.homonym_notes[0].data[0]=='m'); /* Detail survives paging. */
    /* Explicit close clears retained cache, so next composition cannot inherit. */
    page_values[4]=2; page_values[5]=2; page_values[7]=1;
    page_strings[0]=text(pageword,1);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&page)==1);
    int hide[]={4,0,(int)0x81101002u,0};
    IMAuxDrawCallbackStruct hide_draw={"jp.co.justsystem.atokx3.BasicAux",1,4,hide,0,NULL};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hide_draw)==1);
    assert(!a.homonym_visible && !a.homonym_count);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&page)==1);
    assert(!a.homonym_count && atok_adapter_comment(&a,0)->length==0);
    UTFCHAR original_candidate[]={0x6f22,0x5b57};
    UTFCHAR original_comment[]={'n','o','t','e'};
    strings[0]=text(original_candidate,2);
    strings[9]=text(original_comment,4);
    v[4]=1;v[5]=1;v[6]=1;v[7]=1;
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,43,v,19,strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,4,show,0,NULL};
    hs[2]=(int)0x88100002u;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hshow)==1);
    assert(atok_adapter_comment(&a,0)->data[0]=='n');
    hs[2]=(int)0x88100001u;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hshow)==1);
    atok_adapter_focus(&a, 0);
    assert(!a.visible && a.candidates[0].data[0] == 0x6f22);
    assert(!a.homonym_visible && !a.homonym_count && atok_adapter_comment(&a,0)->data[0]=='n');
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == 1 && !a.visible);
    atok_adapter_focus(&a, 1);
    assert(!a.visible); /* Refocus needs a fresh show. */
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == 1 && a.visible);
    show[0] = 3;
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == -1 && a.visible);
    show[0] = 4;
    strings[9].char_length=32769;
    draw = (IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux", 1, 43, v, 19, strings};
    assert(atok_adapter_instruction(&a, IMM_AUX_DRAW_2, &draw) == -1);
    assert(a.comments[0].length==4 && a.comments[0].data[0]=='n');
    strings[9].char_length=4;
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
    IMText boundary_strings[]={text(hword,2),text(meaning,1),text(example,1)};
    int boundary_values[]={7,3,(int)0x88100003u,0,1,2,0x19a0001};
    IMAuxDrawCallbackStruct boundary={"jp.co.justsystem.atokx3.BasicAux",1,7,boundary_values,3,boundary_strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&boundary)==1 && a.homonym_count==1);
    assert(atok_adapter_instruction(&a,IMM_COMMIT,&replace)==1 && !a.homonym_count);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&boundary)==1 && a.homonym_count==1);
    assert(atok_adapter_instruction(&a,IMM_PREEDIT_DONE,NULL)==1 && !a.homonym_count);
    atok_adapter_identity(&request);
    assert(request.aux.aux_index == 0 && request.values[4] == 1 && request.values[0] == 5);
    /* Availability is page-scoped, uses opacity != 0, and malformed updates
     * keep both the previous text and the previous metadata atomically. */
    strings[0]=text(original_candidate,2);
    v[4]=1; v[5]=1; v[6]=1; v[7]=1; v[10]=(int)0x80010001u;
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,43,v,19,strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(atok_adapter_has_homonym(&a,0)==1 && atok_adapter_has_homonym(&a,1)==0);
    v[6]=10;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==-1);
    assert(atok_adapter_has_homonym(&a,0)==1);
    v[6]=1; v[10]=0;
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,43,v,19,strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(atok_adapter_has_homonym(&a,0)==0);
    for (int i=0;i<19;++i) strings[i]=text(NULL,0);
    strings[0]=text(original_candidate,2);
    v[4]=9; v[5]=1; v[6]=9; v[7]=1; v[10]=0; v[18]=(int)0x80010001u;
    draw=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,43,v,19,strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&draw)==1);
    assert(atok_adapter_has_homonym(&a,8)==1 && atok_adapter_has_homonym(&a,9)==0 &&
           atok_adapter_has_homonym(&a,-1)==0);
    atok_adapter_destroy(&a); atok_adapter_destroy(&b);
    puts("PASS adapter: owned text, two-context isolation, validation, preedit deltas, core-only commit");
    return 0;
}
