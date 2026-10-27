#include "atok_adapter.h"
#include <stdio.h>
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
static int valid_electronic_text(const atok_text *text)
{
    for (size_t i = 0; i < text->length; ++i) {
        uint32_t c = text->data[i];
        if (!c) return 0;
        if (c >= 0xd800 && c <= 0xdbff) {
            if (++i >= text->length || text->data[i] < 0xdc00 || text->data[i] > 0xdfff) return 0;
        } else if (c >= 0xdc00 && c <= 0xdfff) return 0;
    }
    return 1;
}
/* Return 1 for a present, valid label (an explicitly empty UTF-16 label is
   present), 0 for an absent slot, and -1 for malformed input. Only a zeroed
   IMText (no encoding, no units and no pointer) means absent; a present label
   must be UTF-16 and must not carry NUL or an unpaired surrogate, so such
   values never reach the wire or the candidate display. */
static int copy_label(atok_text *out, const IMText *in)
{
    if (!in) return 0;
    /* UTF16_CODESET is 0, so encoding cannot signal an absent slot. A slot is
       absent only when it has neither units nor a text pointer (a zeroed
       IMText); a caller-supplied non-NULL buffer with length 0 is a present
       empty label. */
    if (!in->char_length && !in->text.utf_chars)
        return in->encoding==UTF16_CODESET ? 0 : -1;
    if (copy_text(out, in) < 0 || !valid_electronic_text(out)) return -1;
    return 1;
}
static int reject_electronic_metadata(const char *reason)
{
    /* Fixed categories only: never emit dictionary metadata or string data. */
    fprintf(stderr,"LE adapter: electronic metadata rejected reason=%s\n",reason);
    return -1;
}
static int electronic_diag_enabled(void)
{
    /* A diagnostic bundle compiles the narrow electronic dictionary trace in
       by default. Ordinary builds require an explicit value of exactly "1";
       the broader ATOK_IPC_DIAG remains a compatible opt-in. */
#ifdef ATOK_ELECTRONIC_DIAG_DEFAULT
    return 1;
#endif
    const char *diag=getenv("ATOK_ELECTRONIC_DIAG");
    if (diag && !strcmp(diag,"1")) return 1;
    diag=getenv("ATOK_IPC_DIAG");
    return diag && !strcmp(diag,"1");
}
static void diagnose_electronic_metadata(const atok_text *names,const atok_text *paths,
                                         const int *raw_enabled,int n)
{
    /* Explicit opt-in only. Booleans and slot positions are safe to share;
       dictionary names, paths, bodies and their lengths are not. */
    if (!electronic_diag_enabled()) return;
    for (int i=0;i<n;i++) {
        const int name_empty=names[i].length==0;
        const int path_empty=paths[i].length==0;
        const int enabled=raw_enabled[i]!=0;
        /* The usable flag is the adapter's effective value, not the raw LE
           flag. A structurally incomplete slot is never usable. */
        const int usable=enabled&&!name_empty&&!path_empty;
        fprintf(stderr,
            "LE adapter: electronic metadata slot=%d name_empty=%d path_empty=%d enabled=%d usable=%d\n",
            i,name_empty,path_empty,enabled,usable);
    }
}
static void clear_homonyms(atok_adapter *a)
{
    for (int i=0;i<9;++i) { clear(&a->homonym_words[i]); clear(&a->homonym_notes[i]); }
    a->homonym_count=0; a->homonym_visible=0;
    if (!++a->homonym_revision) ++a->homonym_revision;
}
static void clear_availability(atok_adapter *a)
{
    memset(a->homonym_available,0,sizeof(a->homonym_available));
}
static int preedit_all_underline(const atok_adapter *a)
{
    /* Every existing UTF16 unit is underlined: the LE presents an unconverted
       raw reading (the state a byway/prediction query is answered from). */
    if (!a->preedit.length || !a->preedit_feedback) return 0;
    for (size_t i = 0; i < a->preedit.length; ++i)
        if (a->preedit_feedback[i] != IMUnderline) return 0;
    return 1;
}
/* Invalidate a hidden conversion page that has become stale: the next raw
   reading starts its own conversion and the old page must not survive in the
   snapshot. Page replacement is not a composition boundary, so only the
   page-owned state goes away: owned candidate/comment text, per-candidate
   availability, and the page fields. page_revision advances (the consumer's
   hidden-detail and availability checks key on it; zero means "unseen", so
   the non-zero guard mirrors the prediction revision). The homonym cache,
   electronic metadata, composition and prediction cache keep the exact
   lifetime of a page replacement. */
static void invalidate_hidden_page(atok_adapter *a)
{
    for (int i = 0; i < 9; ++i) { clear(&a->candidates[i]); clear(&a->comments[i]); }
    a->total = 0; a->ordinal = 0; a->page_ordinal = 0;
    a->page_count = 0; a->page_start = 0;
    clear_availability(a);
    if (!++a->page_revision) ++a->page_revision;
}
void atok_adapter_clear_prediction(atok_adapter *a)
{
    for (int i = 0; i < 8; ++i) clear(&a->prediction_candidates[i]);
    clear(&a->prediction_label0);
    clear(&a->prediction_label1);
    a->prediction_count = 0;
    a->prediction_cursor = 0;
    a->prediction_has_correct = 0;
    a->prediction_label0_present = 0;
    a->prediction_label1_present = 0;
    a->prediction_visible = 0;
    if (!++a->prediction_revision) ++a->prediction_revision;
}
static int prediction_setdata(atok_adapter *a,const IMAuxDrawCallbackStruct *d)
{
    /* Statically verified byway SetData shape. The count (i5=DataNum) is
       bounded to 1..8 and the cursor (i6) to 0..count; the raw has-correct bit
       (i7) is preserved but never gates display. The whole new set replaces
       any previous advertisement; successive single-candidate pushes are not
       accumulated. Any other 0x8a100003 form is unsupported and reported as
       unrelated (0), never -1: an optional byway message must not trap the
       ordinary input path. All candidates are owned and UTF-16 bounded to
       32768 units; each label (s0/s1) is optional and owned. A present label
       must be valid UTF-16 (no NUL, no unpaired surrogate); an absent slot is
       a zeroed IMText and is distinguished from a present empty label. */
    if (!a->focused) { atok_adapter_clear_prediction(a); return 0; }
    if (d->count_integer_values != 15 || !d->integer_values || !d->string_values) { atok_adapter_clear_prediction(a); return 0; }
    const int *v = d->integer_values;
    if (v[0] != 15 || v[1] != d->count_string_values || v[4] != 0 ||
        v[5] < 1 || v[5] > 8 || v[6] < 0 || v[6] > v[5] ||
        (v[7] != 0 && v[7] != 1) || d->count_string_values != 2 + v[5]) {
        atok_adapter_clear_prediction(a); return 0;
    }
    atok_text next[8]={{0}}; atok_text label0={0}, label1={0};
    int ok=1;
    for (int i=0;i<v[5];++i) {
        if (copy_text(&next[i], &d->string_values[2+i]) < 0 || next[i].length == 0 ||
            !valid_electronic_text(&next[i])) ok=0;
    }
    const int present0=ok?copy_label(&label0,&d->string_values[0]):-1;
    const int present1=ok?copy_label(&label1,&d->string_values[1]):-1;
    if (present0 < 0 || present1 < 0) ok=0;
    if (!ok) {
        for (int i=0;i<v[5];++i) clear(&next[i]);
        clear(&label0); clear(&label1);
        atok_adapter_clear_prediction(a);
        return 0;
    }
    atok_adapter_clear_prediction(a);
    for (int i=0;i<v[5];++i) a->prediction_candidates[i]=next[i];
    a->prediction_count=v[5];
    a->prediction_cursor=v[6];
    a->prediction_has_correct=(uint32_t)v[7];
    a->prediction_label0_present=present0;
    a->prediction_label1_present=present1;
    a->prediction_label0=label0;
    a->prediction_label1=label1;
    a->prediction_visible = 0; /* SetData is not Show. */
    return 1;
}
static void clear_electronic(atok_adapter *a)
{
    for (int i=0;i<10;++i) {
        clear(&a->electronic_names[i]); clear(&a->electronic_paths[i]);
        a->electronic_enabled[i]=0; a->electronic_raw_enabled[i]=0;
    }
    clear(&a->electronic_heading); clear(&a->electronic_body);
    a->electronic_count=0; a->electronic_selected=-1;
}
int atok_adapter_electronic_count(const atok_adapter *a) { return a ? a->electronic_count : 0; }
const atok_text *atok_adapter_electronic_name(const atok_adapter *a,int i) { return a && i>=0 && i<a->electronic_count ? &a->electronic_names[i] : NULL; }
const atok_text *atok_adapter_electronic_path(const atok_adapter *a,int i) { return a && i>=0 && i<a->electronic_count ? &a->electronic_paths[i] : NULL; }
const atok_text *atok_adapter_electronic_body(const atok_adapter *a) { return a ? &a->electronic_body : NULL; }
int atok_adapter_electronic_raw_enabled(const atok_adapter *a,int i) { return a && i>=0 && i<a->electronic_count ? a->electronic_raw_enabled[i] : 0; }
const atok_text *atok_adapter_comment(const atok_adapter *a, int index)
{
    if (index<0 || index>=a->page_count) return NULL;
    return &a->comments[index];
}
int atok_adapter_has_homonym(const atok_adapter *a, int index)
{
    if (!a || index<0 || index>=a->page_count || index>=9) return 0;
    return a->homonym_available[index]!=0;
}
static int homonyms(atok_adapter *a, const IMAuxDrawCallbackStruct *d)
{
    if (!d || !d->integer_values || d->count_integer_values < 5) return -1;
    const int *v=d->integer_values;
    /* The product has no known fixed word-count maximum. The adapter's
       existing owned cache has nine slots, so this is a local capacity. */
    if (v[4] < 0 || v[4] > 9) return -1;
    size_t count=(size_t)v[4];
    if (count > (SIZE_MAX-5)/2 || (size_t)d->count_integer_values != 5+2*count ||
        v[0] != d->count_integer_values || v[1] < 0 ||
        (count && !d->string_values)) return -1;
    size_t declared_strings=(size_t)v[1];
    size_t string_count=0;
    for (size_t i=0;i<count;++i) {
        if (v[5+i] < 0 || string_count>=declared_strings ||
            (size_t)v[5+i] >= declared_strings-string_count) return -1;
        string_count += 1+(size_t)v[5+i];
    }
    if (string_count != declared_strings) return -1;
    atok_text words[9]={{0}}, notes[9]={{0}};
    size_t offset=0;
    for (int i=0;i<v[4];++i) {
        size_t lines=(size_t)v[5+i];
        int ok=copy_text(&words[i],&d->string_values[offset++]);
        size_t total=0, nonempty=0;
        for (size_t j=0;ok>0 && j<lines;++j) {
            const IMText *in=&d->string_values[offset++];
            if (!in || in->encoding!=UTF16_CODESET || in->char_length>MAX_TEXT ||
                (in->char_length && !in->text.utf_chars) || in->char_length>MAX_TEXT-total) { ok=-1; break; }
            total+=in->char_length;
            if (in->char_length) ++nonempty;
        }
        size_t n=total+(nonempty ? nonempty-1 : 0);
        if (ok>0 && n<=MAX_TEXT) {
            notes[i].data=calloc(n+1,sizeof(UTFCHAR));
            if (!notes[i].data) ok=-1;
            else {
                size_t pos=0, emitted=0;
                for (size_t j=0;j<lines;++j) {
                    const IMText *in=&d->string_values[offset-lines+j];
                    if (!in->char_length) continue;
                    if (emitted++) notes[i].data[pos++]='\n';
                    memcpy(notes[i].data+pos,in->text.utf_chars,in->char_length*sizeof(UTFCHAR));
                    pos+=in->char_length;
                }
                notes[i].length=n;
            }
        } else ok=-1;
        if (ok<0) {
            for (int j=0;j<9;++j) { clear(&words[j]); clear(&notes[j]); }
            return -1;
        }
    }
    int visible=a->homonym_visible;
    clear_homonyms(a);
    for (int i=0;i<9;++i) { a->homonym_words[i]=words[i]; a->homonym_notes[i]=notes[i]; }
    a->homonym_count=v[4]; a->homonym_visible=visible;
    if (!++a->homonym_revision) ++a->homonym_revision;
    return 1;
}
static int electronic_metadata(atok_adapter *a,const IMAuxDrawCallbackStruct *d)
{
    if (!d || d->count_integer_values < 6 || !d->integer_values) { clear_electronic(a); return reject_electronic_metadata("layout"); }
    const int *v=d->integer_values;
    int n=v[4];
    if(n<0||n>10||v[0]!=6+n||v[1]!=1+2*n||d->count_integer_values!=v[0]||d->count_string_values!=v[1]||!d->string_values) { clear_electronic(a); return reject_electronic_metadata("layout"); }
    if(v[5]<0||(n==0?v[5]!=0:v[5]>=n)) { clear_electronic(a); return reject_electronic_metadata("selection"); }
    atok_text copyright={0}, names[10]={{0}}, paths[10]={{0}};
    if(copy_text(&copyright,&d->string_values[0])<0 || !valid_electronic_text(&copyright)) { clear(&copyright); clear_electronic(a); return reject_electronic_metadata("copyright-text"); }
    clear(&copyright);
    for(int i=0;i<n;i++) {
        const char *reason=NULL;
        if(copy_text(&names[i],&d->string_values[1+2*i])<0||copy_text(&paths[i],&d->string_values[2+2*i])<0) reason="entry-text";
        else if(!valid_electronic_text(&names[i])||!valid_electronic_text(&paths[i])) reason="entry-text";
        else if(v[6+i]<0||v[6+i]>1) reason="entry-flag";
        if(reason) {
            for(int j=0;j<10;j++){clear(&names[j]);clear(&paths[j]);}
            clear_electronic(a); return reject_electronic_metadata(reason);
        }
    }
    /* The reported LE notification may omit a display name OR a path for a
       slot. Those slots are not displayable, but their position and the LE's
       selection are preserved so tab/switch indices still correlate. Empty
       placeholders are never compared for identity. A repeated non-empty path
       remains ambiguous after LE reordering, so keep rejecting it strictly. */
    for(int i=0;i<n;i++) for(int j=0;j<i;j++)
        if(paths[i].length&&paths[i].length==paths[j].length&&
           !memcmp(paths[i].data,paths[j].data,paths[i].length*sizeof(UTFCHAR))) {
            for(int k=0;k<10;k++){clear(&names[k]);clear(&paths[k]);}
            clear_electronic(a); return reject_electronic_metadata("duplicate");
        }
    clear_electronic(a);
    for(int i=0;i<n;i++){
        a->electronic_names[i]=names[i];a->electronic_paths[i]=paths[i];
        a->electronic_enabled[i]=(names[i].length&&paths[i].length)?v[6+i]:0;
        a->electronic_raw_enabled[i]=v[6+i];
    }
    a->electronic_count=n; a->electronic_selected=v[5]; ++a->electronic_metadata_revision;
    diagnose_electronic_metadata(names,paths,v+6,n);
    return 1;
}
static int electronic_body(atok_adapter *a,const IMAuxDrawCallbackStruct *d)
{
    if (!d || d->count_integer_values < 7 || !d->integer_values) { clear(&a->electronic_heading); clear(&a->electronic_body); ++a->electronic_body_revision; return -1; }
    const int *v=d->integer_values;
    clear(&a->electronic_heading); clear(&a->electronic_body); ++a->electronic_body_revision;
    if(v[0]!=7||v[1]<3||v[1]>32768||d->count_integer_values!=v[0]||d->count_string_values!=v[1]||!d->string_values||v[6]<0||v[6]>v[1]-3||v[1]!=3+v[6]) return -1;
    atok_text h={0},body={0};
    if(copy_text(&h,&d->string_values[0])<0 || !valid_electronic_text(&h)) { clear(&h); return -1; }
    size_t total=0;
    for(int i=0;i<v[6];i++){atok_text s={0};if(copy_text(&s,&d->string_values[3+i])<0||!valid_electronic_text(&s)||s.length>MAX_TEXT-total){clear(&s);clear(&h);return -1;}total+=s.length;clear(&s);}
    body.data=calloc(total+1,sizeof(UTFCHAR)); if(!body.data){clear(&h);return -1;} body.length=total;
    size_t pos=0;
    for(int i=0;i<v[6];i++){atok_text s={0};if(copy_text(&s,&d->string_values[3+i])<0){clear(&s);clear(&h);clear(&body);return -1;}memcpy(body.data+pos,s.data,s.length*sizeof(UTFCHAR));pos+=s.length;clear(&s);}
    a->electronic_heading=h;a->electronic_body=body; return 1;
}
void atok_adapter_init(atok_adapter *a, atok_output_fn output, void *user)
{
    *a = (atok_adapter){.output = output, .user = user};
}
void atok_adapter_destroy(atok_adapter *a)
{
    clear(&a->preedit);
    free(a->preedit_feedback);
    atok_adapter_clear_prediction(a);
    clear_homonyms(a);
    clear_availability(a);
    clear_electronic(a);
    for (int i = 0; i < 9; ++i) { clear(&a->candidates[i]); clear(&a->comments[i]); }
    *a = (atok_adapter){0};
}
void atok_adapter_focus(atok_adapter *a, int focused)
{
    a->focused = !!focused;
    if (!focused) { a->visible = 0; atok_adapter_clear_prediction(a); clear_homonyms(a); clear_availability(a); clear_electronic(a); } /* Preserve composition; focus is not reset. */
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
    /* Every preedit change invalidates the pending prediction, even an
     * unchanged redraw: the LE may not resend the byway payload. */
    atok_adapter_clear_prediction(a);
    /* A focused, hidden session that now holds a fully underlined nonempty
       preedit is drawing a new raw reading (the state a byway/predicate page
       query is answered from). Any hidden conversion page still cached from
       the previous composition is stale: a reverse (converted) or partially
       converted preedit keeps its page, and a visible page is never touched.
       Without this the old page's total/ordinal/page_count and candidates
       survive in the snapshot and block the next raw prediction. */
    if (a->focused && !a->visible && a->page_count && preedit_all_underline(a))
        invalidate_hidden_page(a);
    return 1;
}
static int aux_draw(atok_adapter *a, const IMAuxDrawCallbackStruct *d)
{
    if (!d || !d->aux_name) return -1;
    if (strcmp(d->aux_name, "jp.co.justsystem.atokx3.BasicAux")) return 0;
    if (d->count_integer_values < 4 || !d->integer_values) return -1;
    const int *v = d->integer_values;
    unsigned command = (unsigned)v[2];
    if (command>=0x88100001u && command<=0x88100003u) {
        if (v[0]!=d->count_integer_values || v[1]!=d->count_string_values) return -1;
        if (command==0x88100003u) return homonyms(a,d);
        if (v[0]!=4 || v[1]!=0) return -1;
        a->homonym_visible=command==0x88100001u;
        if (!a->homonym_visible) clear_homonyms(a);
        return 1;
    }
    if(command==0x8c100002u) {
        if (v[0]!=4 || v[1]!=0 || d->count_integer_values!=4 || d->count_string_values!=0) { clear_electronic(a); return -1; }
        clear_electronic(a); return 1;
    }
    if(command==0x8c100003u||command==0x8c100004u) {
        return command==0x8c100003u?electronic_metadata(a,d):electronic_body(a,d);
    }
    if (command >= 0x8a100001u && command <= 0x8a100003u) {
        /* Window type: 0=byway, 1=AutoAbbrev, 2=SubstLearn, 4=ExplainTip. Only
         * byway (0) may set or clear the prediction cache. ExplainTip hides
         * arrive on almost every key and must not revoke a live byway hint.
         * Unknown window shapes are closed: they neither parse further into a
         * fatal state nor revive the cached text. */
        if (command == 0x8a100003u) return prediction_setdata(a, d);
        if (d->count_integer_values != 5 || d->count_string_values != 0 ||
            d->integer_values == NULL ||
            d->integer_values[0] != 5 || d->integer_values[1] != 0) {
            /* A malformed byway message revokes the previous prediction and
               is reported unrelated: optional payload decode failure must
               not trap ordinary input or reach a fatal path. */
            atok_adapter_clear_prediction(a);
            return 0;
        }
        if (!a->focused) return 0;
        unsigned type = (unsigned)d->integer_values[4];
        if (type == 0) {
            if (command == 0x8a100001u) {
                /* A Show alone never resurrects an old cache; stale text and
                   a revoked state stay hidden. */
                if (a->prediction_count) { a->prediction_visible = 1; return 1; }
                return 0;
            }
            atok_adapter_clear_prediction(a); /* 0x8a100002, type=0 */
            return 1;
        }
        return 0;
    }
    if (command < 0x81101001u || command > 0x81101004u) return 0;
    if (v[0] != d->count_integer_values || v[1] != d->count_string_values) return -1;
    if (command == 0x81101001u || command == 0x81101002u) {
        if (v[0] != 4 || v[1] != 0) return -1;
        a->visible = command == 0x81101001u && a->focused;
        if (!a->visible) { clear_homonyms(a); clear_availability(a); clear_electronic(a); }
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
    atok_text comments[9] = {{0}};
    int available[9] = {0};
    for (int i = 0; i < v[6]; ++i) {
        if (copy_text(&next[i], &d->string_values[i]) < 0 ||
            copy_text(&comments[i], &d->string_values[9+i]) < 0) {
            for (int j = 0; j < 9; ++j) { clear(&next[j]); clear(&comments[j]); }
            return -1; /* Do not partially overwrite the previous page. */
        }
        /* The HomonymID is opaque. Signed-negative values are still present;
         * only zero means "no example entry". The trailing list-wide flag at
         * v[9] is not a per-candidate gate and is deliberately ignored. */
        available[i] = (uint32_t)v[10+i] != 0;
    }
    int changed = a->total != v[4] || a->page_start != v[5]-v[7] || a->page_count != v[6];
    for (int i = 0; i < 9; ++i) {
        clear(&a->candidates[i]); a->candidates[i] = next[i];
        clear(&a->comments[i]); a->comments[i] = comments[i];
        a->homonym_available[i] = available[i];
    }
    a->total = v[4]; a->ordinal = v[5]; a->page_count = v[6];
    a->page_ordinal = v[7]; a->page_start = v[5] - v[7];
    ++a->page_revision;
    if(changed) clear_electronic(a);
    /* Page replacement is not a composition boundary. ATOK may not resend
     * the homonym payload when a previous page is revisited. Keep this owned
     * cache; consumers still require an exact match against the current word.
     * Explicit hide, commit, focus loss and session teardown clear it. */
    return 1; /* Page data alone never opens the UI. */
}
int atok_adapter_instruction(atok_adapter *a, unsigned op, const void *operand)
{
    op &= ~IMM_CB_RESULT_REQUIRED;
    switch (op) {
    case IMM_AUX_DRAW_2: return aux_draw(a, operand);
    case IMM_PREEDIT_DRAW: return preedit(a, operand);
    case IMM_PREEDIT_DONE:
        clear(&a->preedit); free(a->preedit_feedback); a->preedit_feedback=NULL; a->caret = 0;
        atok_adapter_clear_prediction(a);
        clear_homonyms(a); clear_availability(a); clear_electronic(a); return 1;
    case IMM_COMMIT: {
        atok_text check = {0};
        if (copy_text(&check, operand) < 0) { atok_adapter_clear_prediction(a); return -1; }
        clear(&check);
        atok_adapter_clear_prediction(a);
        clear_homonyms(a);
        clear_availability(a);
        clear_electronic(a);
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
