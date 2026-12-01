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
static int reject_electronic_metadata(const char *reason)
{
    /* Fixed categories only: never emit dictionary metadata or string data. */
    fprintf(stderr,"LE adapter: electronic metadata rejected reason=%s\n",reason);
    /* Electronic dictionary metadata is optional.  Once recognized, malformed
       metadata revokes its cache but must not abort the enclosing LE callback. */
    return 1;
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
    for (int i=0;i<ATOK_HOMONYM_MAX;++i) { clear(&a->homonym_words[i]); clear(&a->homonym_notes[i]); }
    memset(a->homonym_ids,0,sizeof(a->homonym_ids));
    a->homonym_page_revision=0;
    a->homonym_count=0; a->homonym_visible=0;
    a->homonym_suppressed=0; a->homonym_suppressed_ordinal=0;
    if (!++a->homonym_revision) ++a->homonym_revision;
}
static void clear_availability(atok_adapter *a)
{
    memset(a->homonym_available,0,sizeof(a->homonym_available));
    memset(a->candidate_homonym_ids,0,sizeof(a->candidate_homonym_ids));
}
static void clear_hidden_page_reverse(atok_adapter *a)
{
    free(a->hidden_page_reverse);
    free(a->hidden_page_preedit);
    a->hidden_page_reverse=NULL;
    a->hidden_page_preedit=NULL;
    a->hidden_page_reverse_length=0;
    a->hidden_page_reverse_valid=0;
}
static void remember_hidden_page_reverse(atok_adapter *a)
{
    clear_hidden_page_reverse(a);
    if (!a->page_count) return;
    uint8_t *map=NULL;
    UTFCHAR *text=NULL;
    if (a->preedit.length) {
        map=calloc(a->preedit.length,sizeof(*map));
        text=calloc(a->preedit.length,sizeof(*text));
        if (!map || !text || !a->preedit.data || !a->preedit_feedback) {
            free(map);
            free(text);
            return;
        }
        for (size_t i=0;i<a->preedit.length;++i)
            map[i]=(a->preedit_feedback && (a->preedit_feedback[i]&IMReverse)) != 0;
        memcpy(text,a->preedit.data,a->preedit.length*sizeof(*text));
    }
    a->hidden_page_reverse=map;
    a->hidden_page_preedit=text;
    a->hidden_page_reverse_length=a->preedit.length;
    a->hidden_page_reverse_valid=1;
}
static int hidden_page_reverse_changed(const atok_adapter *a)
{
    if (!a->hidden_page_reverse_valid) return 0;
    size_t n=a->hidden_page_reverse_length>a->preedit.length ?
        a->hidden_page_reverse_length : a->preedit.length;
    for (size_t i=0;i<n;++i) {
        int before=i<a->hidden_page_reverse_length && a->hidden_page_reverse[i];
        int after=i<a->preedit.length && a->preedit_feedback &&
            (a->preedit_feedback[i]&IMReverse);
        if (before!=after) return 1;
        if (before && (!a->hidden_page_preedit || !a->preedit.data ||
                       a->hidden_page_preedit[i]!=a->preedit.data[i])) return 1;
    }
    return 0;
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
    clear_hidden_page_reverse(a);
    for (int i = 0; i < 9; ++i) { clear(&a->candidates[i]); clear(&a->comments[i]); }
    a->total = 0; a->ordinal = 0; a->page_ordinal = 0;
    a->page_count = 0; a->page_start = 0;
    clear_availability(a);
    if (!++a->page_revision) ++a->page_revision;
}
void atok_adapter_clear_prediction(atok_adapter *a)
{
    clear(&a->prediction_text);
    for (int i=0;i<8;++i) clear(&a->prediction_candidates[i]);
    a->prediction_count=0; a->prediction_cursor=0;
    a->prediction_kind=0;
    a->prediction_visible = 0;
    if (!++a->prediction_revision) ++a->prediction_revision;
}
void atok_adapter_clear_explain(atok_adapter *a)
{
    for (int i=0;i<ATOK_EXPLAIN_MAX;++i) {
        clear(&a->explain_texts[i]); clear(&a->explain_flags[i]);
        a->explain_types[i]=0;
    }
    a->explain_count=0;
    a->explain_visible=0;
    if (!++a->explain_revision) ++a->explain_revision;
}
/* Decode an observed 0x87100003 ExplainView SetData into the owned cache.
 * The whole payload is validated into staging storage first and swapped in
 * with a single revision advance, so a reader never observes a partial set.
 * Every malformed/unsupported shape revokes the previous cache and is
 * reported unrelated (0): this optional payload must not trap ordinary input
 * nor reach a fatal LE error path. */
static int explain_setdata(atok_adapter *a,const IMAuxDrawCallbackStruct *d)
{
    if (!a->focused) { atok_adapter_clear_explain(a); return 0; }
    const int *v = d ? d->integer_values : NULL;
    atok_text texts[ATOK_EXPLAIN_MAX] = {{0}}, flags[ATOK_EXPLAIN_MAX] = {{0}};
    uint32_t types[ATOK_EXPLAIN_MAX] = {0};
    int n = -1, ok = 0;
    if (!d || !v || d->count_integer_values < 5 || v[0] != (int)d->count_integer_values ||
        v[1] != (int)d->count_string_values || v[2] != (int)0x87100003u || v[3] != 0 ||
        v[4] < 0 || v[4] > ATOK_EXPLAIN_MAX) goto done;
    n = v[4];
    if (d->count_integer_values != 5 + n) goto done;
    if (n == 0) {
        /* The observed product has no zero-entry clear. Accept it only as an
         * explicit empty replacement, documented as connector policy. */
        if (d->count_string_values != 0) goto done;
        ok = 1;
        goto done;
    }
    if (d->count_string_values != 2*n || !d->string_values) goto done;
    size_t total = 0;
    for (int i=0;i<n;++i) {
        uint32_t type = (uint32_t)v[5+i];
        if (type != 0 && type != 2 && type != 3 && type != 4) goto done;
        types[i] = type;
        if (copy_text(&texts[i], &d->string_values[2*i]) < 0) goto done;
        if (!texts[i].length || texts[i].length > ATOK_EXPLAIN_MAX_UNITS ||
            !valid_electronic_text(&texts[i])) goto done;
        if (copy_text(&flags[i], &d->string_values[2*i+1]) < 0) goto done;
        if (flags[i].length != texts[i].length) goto done;
        for (size_t j=0;j<flags[i].length;++j)
            if (flags[i].data[j] != '0' && flags[i].data[j] != '1') goto done;
        total += texts[i].length;
        if (total > ATOK_EXPLAIN_TOTAL_UNITS) goto done;
    }
    ok = 1;
done:
    if (!ok) {
        for (int i=0;i<ATOK_EXPLAIN_MAX;++i) { clear(&texts[i]); clear(&flags[i]); }
        atok_adapter_clear_explain(a);
        return 0;
    }
    for (int i=0;i<ATOK_EXPLAIN_MAX;++i) { clear(&a->explain_texts[i]); clear(&a->explain_flags[i]); }
    for (int i=0;i<n;++i) {
        a->explain_texts[i]=texts[i];
        a->explain_flags[i]=flags[i];
        a->explain_types[i]=types[i];
    }
    a->explain_count=n;
    a->explain_visible=0; /* SetData is not Show. */
    if (!++a->explain_revision) ++a->explain_revision;
    return 1;
}
static int prediction_setdata(atok_adapter *a,const IMAuxDrawCallbackStruct *d)
{
    if (!a->focused) { atok_adapter_clear_prediction(a); return 0; }
    /* Exact observed single-candidate shape. Any other 0x8a100003 form is
       unsupported and is reported as unrelated (0), never -1: an optional
       byway message must not trap the ordinary input path. Unsupported shapes
       revoke the previous prediction, are never decoded as type 0, and
       DataNum>1 stays closed (no experiment flag). */
    if (d->count_integer_values != 15 ||
        !d->integer_values || !d->string_values) { atok_adapter_clear_prediction(a); return 0; }
    const int *v = d->integer_values;
    if (v[0] != 15 || v[1] != d->count_string_values || v[4] != 0 ||
        v[5] < 1 || v[5] > 8 || v[6] < 0 || v[6] > v[5] ||
        (v[7] != 0 && v[7] != 1) || (unsigned)d->count_string_values != 2u+(unsigned)v[5]) {
        atok_adapter_clear_prediction(a); return 0;
    }
    /* Multiple candidates are supported only for the observed proofreading
       label, never generalized to arbitrary multi-candidate byway payloads. */
    const IMText *label=&d->string_values[1];
    int proofreading=label->encoding==UTF16_CODESET && label->char_length==3 &&
        label->text.utf_chars && label->text.utf_chars[0]==0x9078 &&
        label->text.utf_chars[1]==0x629e && label->text.utf_chars[2]==':';
    /* Name-change correction SetData was observed with s1 genuinely absent:
       the entire IMText descriptor is zero-initialized, unlike an empty UTF16
       label. Restrict this discriminator to the one-candidate shape; ordinary
       labeled suggestions (including 省入力候補:) remain kind 1. */
    int absent_name_change = v[5]==1 && label->encoding==0 &&
        label->char_length==0 && label->text.utf_chars==NULL;
    proofreading = proofreading || absent_name_change;
    if (v[5]>1 && !proofreading) { atok_adapter_clear_prediction(a); return 0; }
    atok_text next[8]={{0}};
    for (int i=0;i<v[5];++i) {
        if (copy_text(&next[i],&d->string_values[2+i])<0 || !next[i].length || !valid_electronic_text(&next[i])) {
            for(int j=0;j<8;++j) clear(&next[j]);
            atok_adapter_clear_prediction(a); return 0;
        }
    }
    /* Keep the legacy single-text view independently owned, but never move
       the authoritative candidate out of the indexed selection array. */
    atok_text legacy={0};
    if (v[5]==1 && copy_text(&legacy,&d->string_values[2])<0) {
        for(int j=0;j<8;++j) clear(&next[j]);
        atok_adapter_clear_prediction(a); return 0;
    }
    atok_adapter_clear_prediction(a);
    for(int i=0;i<v[5];++i) a->prediction_candidates[i]=next[i];
    a->prediction_count=v[5]; a->prediction_cursor=v[6];
    a->prediction_kind=proofreading?2:1;
    a->prediction_text=legacy;
    a->prediction_visible = 0; /* SetData is not Show. */
    return 1;
}
static void clear_electronic(atok_adapter *a)
{
    a->electronic_key_granted=0;
    for (int i=0;i<10;++i) {
        clear(&a->electronic_names[i]); clear(&a->electronic_paths[i]);
        a->electronic_enabled[i]=0; a->electronic_raw_enabled[i]=0;
    }
    clear(&a->electronic_heading); clear(&a->electronic_body); clear(&a->electronic_lookup_prefix);
    a->electronic_count=0; a->electronic_selected=-1;
}
void atok_adapter_key_transaction_begin(atok_adapter *a)
{
    if (!a) return;
    if (!++a->electronic_key_generation) ++a->electronic_key_generation;
    a->electronic_key_active=1; a->electronic_key_observed=0; a->electronic_key_granted=0;
    a->electronic_key_invalidated=0;
}
void atok_adapter_key_transaction_finish(atok_adapter *a,int succeeded)
{
    if (!a) return;
    a->electronic_key_granted=!!succeeded && a->electronic_key_active &&
        !a->electronic_key_invalidated &&
        a->electronic_key_observed==7u;
    if(a->electronic_key_granted) {
        a->electronic_key_granted_generation=a->electronic_key_generation;
        a->electronic_key_metadata_revision=a->electronic_metadata_revision;
        a->electronic_key_body_revision=a->electronic_body_revision;
        a->electronic_key_selected=a->electronic_selected;
    }
    a->electronic_key_active=0;
}
int atok_adapter_current_span_cache_fresh(atok_adapter *a,int consume)
{
    if (!a || !a->electronic_key_granted || a->electronic_key_active ||
        a->electronic_key_granted_generation!=a->electronic_key_generation ||
        a->electronic_key_metadata_revision!=a->electronic_metadata_revision ||
        a->electronic_key_body_revision!=a->electronic_body_revision ||
        a->electronic_key_selected!=a->electronic_selected) return 0;
    if (consume) a->electronic_key_granted=0;
    return 1;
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
uint32_t atok_adapter_candidate_homonym_id(const atok_adapter *a, int index)
{
    if (!a || index<0 || index>=9) return 0u;
    return a->candidate_homonym_ids[index];
}
uint32_t atok_adapter_homonym_id(const atok_adapter *a, int index)
{
    if (!a || index<0 || index>=a->homonym_count) return 0u;
    return a->homonym_ids[index];
}
/* The product client pairs a candidate with the group entry carrying the same
 * HomonymID; no text comparison is involved. Zero is never an identity, an id
 * no entry carries pairs nothing, and an id carried by two entries is
 * ambiguous. A cached group is only pairable while it belongs to the current
 * page generation, because a page notification can arrive without a group. */
int atok_adapter_homonym_pair(const atok_adapter *a, int index)
{
    if (!a || index<0 || index>=9 || index>=a->page_count || !a->homonym_count) return -1;
    uint32_t id=a->candidate_homonym_ids[index];
    if (!id || a->homonym_page_revision!=a->page_revision) return -1;
    int found=-1;
    for (int i=0;i<a->homonym_count;++i) {
        if (a->homonym_ids[i]!=id) continue;
        if (found>=0) return -1;
        found=i;
    }
    return found;
}
static int valid_homonym_string(const IMText *in)
{
    return in && in->encoding==UTF16_CODESET && in->char_length<=MAX_TEXT &&
        (in->char_length==0 || in->text.utf_chars);
}
static int homonym_diag_enabled(void)
{
    const char *value=getenv("ATOK_HOMONYM_DIAG");
    return value && !strcmp(value,"1");
}
static int reject_homonym_notification(atok_adapter *a,const char *reason)
{
    /* Homonym detail is an optional cache, not input-state control. A malformed
       recognized update revokes the old cache atomically but must not turn a
       recoverable detail problem into a fatal LE callback. */
    clear_homonyms(a);
    if (homonym_diag_enabled())
        fprintf(stderr,"LE adapter: homonym outcome=rejected reason=%s\n",reason);
    return 0;
}
static int homonyms(atok_adapter *a, const IMAuxDrawCallbackStruct *d)
{
    if (!d || !d->integer_values || d->count_integer_values < 5)
        return reject_homonym_notification(a,"layout");
    const int *v=d->integer_values;
    /* ATOK_HOMONYM_MAX is an explicit connector capacity, not a product
     * maximum. The observed real notification contains ten entries. */
    if (v[4] < 0) return reject_homonym_notification(a,"count");
    size_t count=(size_t)v[4];
    if (count > (SIZE_MAX-5)/2 || (size_t)d->count_integer_values != 5+2*count ||
        v[0] != d->count_integer_values || v[1] < 0 ||
        (count && !d->string_values)) return reject_homonym_notification(a,"envelope");
    size_t declared_strings=(size_t)v[1];
    size_t string_count=0;
    for (size_t i=0;i<count;++i) {
        if (v[5+i] < 0 || string_count>=declared_strings ||
            (size_t)v[5+i] >= declared_strings-string_count)
            return reject_homonym_notification(a,"string-count");
        string_count += 1+(size_t)v[5+i];
    }
    if (string_count != declared_strings) return reject_homonym_notification(a,"string-count");
    if (count > ATOK_HOMONYM_MAX) {
        /* Validate an oversized but structurally valid group completely before
         * suppressing it whole. Malformed envelopes stay atomic (-1); a valid
         * over-limit notification is handled non-fatally and revokes stale
         * detail instead of killing the worker. */
        size_t offset=0;
        for (size_t i=0;i<count;++i) {
            if (!valid_homonym_string(&d->string_values[offset++]))
                return reject_homonym_notification(a,"text");
            size_t lines=(size_t)v[5+i];
            size_t total=0,nonempty=0;
            for (size_t j=0;j<lines;++j) {
                const IMText *line=&d->string_values[offset++];
                if (!valid_homonym_string(line) || line->char_length>MAX_TEXT-total)
                    return reject_homonym_notification(a,"text");
                total+=line->char_length;
                if (line->char_length) ++nonempty;
            }
            if (total+(nonempty ? nonempty-1 : 0)>MAX_TEXT)
                return reject_homonym_notification(a,"text-limit");
        }
        if (homonym_diag_enabled())
            fprintf(stderr,"LE adapter: homonym entries=%zu outcome=suppressed\n",count);
        clear_homonyms(a);
        a->homonym_suppressed=1;
        a->homonym_suppressed_ordinal=a->ordinal;
        return 1;
    }
    atok_text words[ATOK_HOMONYM_MAX]={{0}}, notes[ATOK_HOMONYM_MAX]={{0}};
    uint32_t ids[ATOK_HOMONYM_MAX]={0};
    size_t offset=0;
    for (int i=0;i<v[4];++i) {
        size_t lines=(size_t)v[5+i];
        /* The trailing column carries the same opaque HomonymID the page sent
         * for the candidate, so it is retained next to the entry text. */
        ids[i]=(uint32_t)v[5+(size_t)v[4]+i];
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
            for (int j=0;j<ATOK_HOMONYM_MAX;++j) { clear(&words[j]); clear(&notes[j]); }
            return reject_homonym_notification(a,"text");
        }
    }
    int visible=a->homonym_visible;
    clear_homonyms(a);
    for (int i=0;i<ATOK_HOMONYM_MAX;++i) { a->homonym_words[i]=words[i]; a->homonym_notes[i]=notes[i]; a->homonym_ids[i]=ids[i]; }
    a->homonym_count=v[4]; a->homonym_visible=visible;
    /* Pairing a candidate with an entry is only trusted while the group and the
     * page come from the same notification generation. */
    a->homonym_page_revision=a->page_revision;
    /* clear_homonyms() cleared a previous suppression marker. */
    if (!++a->homonym_revision) ++a->homonym_revision;
    if (homonym_diag_enabled()) {
        /* Ids and counts only: never the group text, a candidate or the input. */
        fprintf(stderr,"LE adapter: homonym entries=%zu outcome=retained ids=",count);
        for (size_t i=0;i<count;++i) fprintf(stderr,"%s%08x",i?",":"",ids[i]);
        fprintf(stderr,"\n");
    }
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
    if (!d || d->count_integer_values < 7 || !d->integer_values) { clear(&a->electronic_heading); clear(&a->electronic_body); clear(&a->electronic_lookup_prefix); ++a->electronic_body_revision; return 1; }
    const int *v=d->integer_values;
    clear(&a->electronic_heading); clear(&a->electronic_body); clear(&a->electronic_lookup_prefix); ++a->electronic_body_revision;
    if(v[0]!=7||v[1]<3||v[1]>32768||d->count_integer_values!=v[0]||d->count_string_values!=v[1]||!d->string_values||v[6]<0||v[6]>v[1]-3||v[1]!=3+v[6]) return 1;
    atok_text h={0},prefix={0},body={0};
    if(copy_text(&h,&d->string_values[0])<0 || !valid_electronic_text(&h)) { clear(&h); return 1; }
    if(copy_text(&prefix,&d->string_values[2])<0 || !valid_electronic_text(&prefix)) { clear(&h); clear(&prefix); return 1; }
    size_t total=0;
    for(int i=0;i<v[6];i++){atok_text s={0};if(copy_text(&s,&d->string_values[3+i])<0||!valid_electronic_text(&s)||s.length>MAX_TEXT-total){clear(&s);clear(&h);clear(&prefix);return 1;}total+=s.length;clear(&s);}
    body.data=calloc(total+1,sizeof(UTFCHAR)); if(!body.data){clear(&h);clear(&prefix);return 1;} body.length=total;
    size_t pos=0;
    for(int i=0;i<v[6];i++){atok_text s={0};if(copy_text(&s,&d->string_values[3+i])<0){clear(&s);clear(&h);clear(&prefix);clear(&body);return 1;}memcpy(body.data+pos,s.data,s.length*sizeof(UTFCHAR));pos+=s.length;clear(&s);}
    a->electronic_heading=h;a->electronic_lookup_prefix=prefix;a->electronic_body=body; return 1;
}
void atok_adapter_init(atok_adapter *a, atok_output_fn output, void *user)
{
    *a = (atok_adapter){.output = output, .user = user, .window_action_origin=3};
}
void atok_adapter_window_actions_begin(atok_adapter *a, unsigned origin)
{
    if (!a) return;
    for (size_t i=0;i<a->window_action_count;++i) clear(&a->window_actions[i].selected_dictionary_id);
    a->window_action_count=0; a->window_action_overflow=0;
    a->window_action_origin=origin>=1 && origin<=3 ? origin : 3;
}
size_t atok_adapter_window_action_mark(const atok_adapter *a)
{ return a ? a->window_action_count : 0; }
int atok_adapter_window_actions_truncate(atok_adapter *a, size_t mark)
{
    if (!a || mark > a->window_action_count) return -1;
    for (size_t i=mark;i<a->window_action_count;++i)
        clear(&a->window_actions[i].selected_dictionary_id);
    a->window_action_count=mark;
    return 0;
}
size_t atok_adapter_window_action_count(const atok_adapter *a)
{ return a && !a->window_action_overflow ? a->window_action_count : 0; }
const atok_window_action *atok_adapter_window_action_at(const atok_adapter *a,size_t index)
{ return a && !a->window_action_overflow && index<a->window_action_count ? &a->window_actions[index] : NULL; }
void atok_adapter_destroy(atok_adapter *a)
{
    clear(&a->preedit);
    free(a->preedit_feedback);
    clear_hidden_page_reverse(a);
    atok_adapter_clear_prediction(a);
    atok_adapter_clear_explain(a);
    clear_homonyms(a);
    clear_availability(a);
    clear_electronic(a);
    atok_adapter_window_actions_begin(a,3);
    for (int i = 0; i < 9; ++i) { clear(&a->candidates[i]); clear(&a->comments[i]); }
    *a = (atok_adapter){0};
}
void atok_adapter_focus(atok_adapter *a, int focused)
{
    a->focused = !!focused;
    if (!focused) { a->electronic_key_granted=0; a->electronic_key_active=0; a->visible = 0; remember_hidden_page_reverse(a); atok_adapter_clear_prediction(a); atok_adapter_clear_explain(a); clear_homonyms(a); clear_availability(a); clear_electronic(a); } /* Preserve composition; focus is not reset. */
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
    a->electronic_key_granted=0;
    if(a->electronic_key_active)a->electronic_key_invalidated=1;
    /* Every preedit change invalidates the pending prediction, even an
     * unchanged redraw: the LE may not resend the byway payload. */
    atok_adapter_clear_prediction(a);
    /* Preserve the legacy raw-reading invalidation. Also revoke a retained
       hidden page when its reverse-decoration map, captured at HIDE, changes:
       this marks movement to a different converted preedit region even when
       the new region is not fully underlined. Visible pages are untouched. */
    if (a->focused && !a->visible && a->page_count &&
        (preedit_all_underline(a) || hidden_page_reverse_changed(a)))
        invalidate_hidden_page(a);
    return 1;
}
static int aux_draw(atok_adapter *a, const IMAuxDrawCallbackStruct *d)
{
    if (!d || !d->aux_name) return -1;
    if (strcmp(d->aux_name, "jp.co.justsystem.atokx3.BasicAux")) return 0;
    if (!d->integer_values || d->count_integer_values < 3) return -1;
    const int *v = d->integer_values;
    unsigned command = (unsigned)v[2];
    if (d->count_integer_values < 4) {
        if (command==0x8c100001u || command==0x8c100005u || command==0x8c100002u ||
            command==0x88100001u || command==0x88100002u) {
            if(command>=0x8c100001u&&command<=0x8c100005u) a->electronic_key_observed=0;
            for(size_t i=0;i<a->window_action_count;++i)clear(&a->window_actions[i].selected_dictionary_id);
            a->window_action_count=0; a->window_action_overflow=1;
            return 0; /* A recognizable truncated window control is optional. */
        }
        if (command==0x88100003u) return homonyms(a,d);
        return -1;
    }
    if (command==0x8c100001u || command==0x8c100005u || command==0x8c100002u ||
        command==0x88100001u || command==0x88100002u) {
        unsigned family=(command&0xffff0000u)==0x88100000u?1u:2u;
        unsigned kind=(command==0x8c100001u||command==0x88100001u)?1u:
                      (command==0x8c100005u?2u:3u);
        int valid=(v[0]==(int)d->count_integer_values && v[1]==(int)d->count_string_values &&
            v[0]==4 && v[1]==0 && d->count_integer_values==4 && d->count_string_values==0 && v[3]==0);
        if (!valid) {
            if(family==2) a->electronic_key_observed=0;
            for(size_t j=0;j<a->window_action_count;++j)clear(&a->window_actions[j].selected_dictionary_id);
            a->window_action_count=0; a->window_action_overflow=1;
            return 0; /* Optional malformed controls are always nonfatal. */
        } else if (a->window_action_count>=ATOK_WINDOW_ACTION_MAX) {
            a->window_action_overflow=1;
            for(size_t i=0;i<a->window_action_count;++i)clear(&a->window_actions[i].selected_dictionary_id);
            a->window_action_count=0;
        } else if(valid) {
        uint64_t seq=++a->window_action_sequence; if(!seq)seq=++a->window_action_sequence;
        atok_window_action action={seq,family,kind,a->window_action_origin,{0}};
        /* Capture the path at the notification boundary. LE metadata can be
         * replaced by an internal dictionary scan before the FE consumes the
         * batch, so retaining only electronic_selected would race. The path
         * remains process-local and is translated by the worker to a stable ID. */
        if(family==2 && kind==1 && a->electronic_selected>=0 &&
           a->electronic_selected<a->electronic_count && a->electronic_paths[a->electronic_selected].length) {
            const atok_text *path=&a->electronic_paths[a->electronic_selected];
            action.selected_dictionary_id.data=calloc(path->length+1,sizeof(UTFCHAR));
            if(!action.selected_dictionary_id.data) {
                for(size_t j=0;j<a->window_action_count;++j)clear(&a->window_actions[j].selected_dictionary_id);
                a->window_action_overflow=1; a->window_action_count=0; return 1;
            }
            memcpy(action.selected_dictionary_id.data,path->data,path->length*sizeof(UTFCHAR));
            action.selected_dictionary_id.length=path->length;
        }
        a->window_actions[a->window_action_count++]=action;
        }
        /* Electronic control notifications are new; legacy hide already
         * clears its body/metadata below, while homonym commands must fall
         * through to retain their existing cache and visibility semantics. */
        if(family==2 && command!=0x8c100002u) {
            if(a->electronic_key_active && a->window_action_origin==1 && command==0x8c100001u)
                a->electronic_key_observed|=4u;
            return 1;
        }
    }
    if (command>=0x88100001u && command<=0x88100003u) {
        /* A malformed optional SetData envelope is still a recognized
           homonym update: revoke stale detail and continue ordinary input. */
        if (command==0x88100003u) return homonyms(a,d);
        if (v[0]!=d->count_integer_values || v[1]!=d->count_string_values) return -1;
        if (v[0]!=4 || v[1]!=0) return -1;
        a->homonym_visible=command==0x88100001u;
        if (!a->homonym_visible) clear_homonyms(a);
        return 1;
    }
    if(command==0x8c100002u) {
        a->electronic_key_observed=0; a->electronic_key_invalidated=1;
        if (v[0]!=4 || v[1]!=0 || d->count_integer_values!=4 || d->count_string_values!=0) { clear_electronic(a); return -1; }
        clear_electronic(a); return 1;
    }
    if(command==0x8c100003u||command==0x8c100004u) {
        int rc=command==0x8c100003u?electronic_metadata(a,d):electronic_body(a,d);
        if(a->electronic_key_active && a->window_action_origin==1) {
            unsigned bit=command==0x8c100003u?1u:2u;
            int complete=rc>0;
            if(command==0x8c100004u)
                complete=complete&&a->electronic_heading.length&&
                    a->electronic_body.length;
            if(complete)a->electronic_key_observed|=bit;
            else a->electronic_key_observed&=~bit;
        }
        return rc;
    }
    if (command >= 0x87100001u && command <= 0x87100003u) {
        /* ExplainView family. The envelope counts must describe the frame
         * exactly; a malformed optional message revokes the cache and is
         * unrelated (0), never a fatal error. Show only opens a cache that a
         * preceding SetData established (no resurrection). Hide is idempotent
         * and always advances the revision. */
        if (!d->integer_values || v[0] != (int)d->count_integer_values ||
            v[1] != (int)d->count_string_values) {
            atok_adapter_clear_explain(a);
            return 0;
        }
        if (command == 0x87100003u) return explain_setdata(a, d);
        if (d->count_integer_values != 4 || d->count_string_values != 0 || v[3] != 0) {
            atok_adapter_clear_explain(a);
            return 0;
        }
        if (command == 0x87100001u) {
            if (!a->explain_count) return 0; /* Show alone never resurrects. */
            a->explain_visible = 1;
            if (!++a->explain_revision) ++a->explain_revision;
            return 1;
        }
        atok_adapter_clear_explain(a);
        return 1;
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
        if (!a->visible) {
            remember_hidden_page_reverse(a);
            a->electronic_key_granted=0;
            if(a->electronic_key_active)a->electronic_key_invalidated=1;
            clear_homonyms(a); clear_availability(a); clear_electronic(a);
        } else clear_hidden_page_reverse(a);
        return 1;
    }
    if (command == 0x81101004u) {
        if (v[0] != 6 || v[1] != 0) return -1;
        /* A delayed ordinal-only update can follow page invalidation. There is
         * then no page state to mutate; ignore the stale payload nonfatally. */
        if (!a->page_count) return 1;
        if (v[4] < 1 || v[4] > a->total ||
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
    uint32_t page_ids[9] = {0};
    for (int i = 0; i < v[6]; ++i) {
        if (copy_text(&next[i], &d->string_values[i]) < 0 ||
            copy_text(&comments[i], &d->string_values[9+i]) < 0) {
            for (int j = 0; j < 9; ++j) { clear(&next[j]); clear(&comments[j]); }
            return -1; /* Do not partially overwrite the previous page. */
        }
        /* The HomonymID is opaque. Signed-negative values are still present;
         * only zero means "no example entry". The trailing list-wide flag at
         * v[9] is not a per-candidate gate and is deliberately ignored. */
        page_ids[i] = (uint32_t)v[10+i];
        available[i] = page_ids[i] != 0;
    }
    int changed = a->total != v[4] || a->page_start != v[5]-v[7] || a->page_count != v[6];
    for (int i = 0; i < 9; ++i) {
        clear(&a->candidates[i]); a->candidates[i] = next[i];
        clear(&a->comments[i]); a->comments[i] = comments[i];
        a->homonym_available[i] = available[i];
        a->candidate_homonym_ids[i] = page_ids[i];
    }
    if (homonym_diag_enabled()) {
        /* Ids and counts only: never a candidate string or the input. */
        fprintf(stderr,"LE adapter: homonym page slots=%d ids=",v[6]);
        for (int i=0;i<v[6];++i) fprintf(stderr,"%s%08x",i?",":"",page_ids[i]);
        fprintf(stderr,"\n");
    }
    a->total = v[4]; a->ordinal = v[5]; a->page_count = v[6];
    a->page_ordinal = v[7]; a->page_start = v[5] - v[7];
    ++a->page_revision;
    remember_hidden_page_reverse(a);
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
        a->electronic_key_granted=0;
        if(a->electronic_key_active)a->electronic_key_invalidated=1;
        clear(&a->preedit); free(a->preedit_feedback); a->preedit_feedback=NULL; a->caret = 0;
        atok_adapter_clear_prediction(a);
        atok_adapter_clear_explain(a);
        clear_homonyms(a); clear_availability(a); clear_electronic(a);
        invalidate_hidden_page(a); return 1;
    case IMM_COMMIT: {
        a->electronic_key_granted=0;
        if(a->electronic_key_active)a->electronic_key_invalidated=1;
        atok_text check = {0};
        if (copy_text(&check, operand) < 0) { atok_adapter_clear_prediction(a); atok_adapter_clear_explain(a); return -1; }
        clear(&check);
        atok_adapter_clear_prediction(a);
        atok_adapter_clear_explain(a);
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
