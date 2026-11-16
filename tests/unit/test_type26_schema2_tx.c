/* Fake-ops RED fixture for the proposed schema2 worker transaction API.
 *
 * Investigation artifact only.  This TU links:
 *   - the REAL repository worker_dictionary.c (separate TU),
 *   - the REAL repository atok_adapter.c,
 *   - fake host_* / host_correction_* symbols and fake worker_dictionary_ops,
 *   - WEAK fallback definitions of the transaction API.
 *
 * Against HEAD (no repository implementation) the weak stubs link, every mode
 * fails at runtime: that is the RED evidence.  Against a future repository
 * implementation (or the draft_worker_correction.c reference), the strong
 * definitions win and the same modes must all print GREEN.
 *
 * Modes and the contract they pin:
 *   order            settings [辞書引き] order display, selected provider not
 *                    fronted, ids = settings-order positions, owned bodies
 *   rotate           public ids/names stable across LE slot rotation
 *   identity-gap     span-only ids are assigned independently of q19 identity
 *   identity-partial partial q19 publication does not constrain display ids
 *   dup-path         ambiguous current raw-enabled path => STALE, no select
 *   select-fail      provider select rejected: no partial result, original
 *                    provider/body restored, scope balanced
 *   restore-fail     restore rejected with another provider selected: UNPROVEN
 *   input-drift      preedit/feedback mutated after capture => UNPROVEN before
 *                    any LE select
 *   body-alias       same selected index, different body after capture =>
 *                    UNPROVEN before any LE select
 *   output-seen      COMMIT observed inside the outer output scope =>
 *                    OUTPUT_SEEN, dropped, no further provider selects, sticky
 *   invalid-body     malformed published body => whole transaction fails,
 *                    original restored, no partial result
 *   owned-result     result is independent of later adapter mutation; the
 *                    display-only result is rejected by the schema1 renderer
 *   single-cached    one raw-enabled provider: one entry, ZERO host selects
 *                    (schema1-era read-only behaviour preserved)
 *
 * Every mode additionally asserts: the outer output scope is balanced
 * (query_active()==0 afterwards), no host span/resource scope was opened in
 * Stage 1, no transport send happened, and a failed run leaves a fully empty
 * result.  Build/run via build_run.sh (Docker, no real LE).
 */
#define _GNU_SOURCE
#include "worker_dictionary.h"
#include "native_store.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* weak fallbacks: HEAD links these, an implementation overrides them */
/* ------------------------------------------------------------------ */
__attribute__((weak)) int worker_dictionary_correction_transaction(
    host_session *s,host_correction_capture *c,uint32_t f,
    const worker_dictionary_ops *o,worker_q26_tx_result *r)
{(void)s;(void)c;(void)f;(void)o;if(r)memset(r,0,sizeof *r);return WORKER_Q26_TX_INTERNAL;}
__attribute__((weak)) void worker_dictionary_correction_result_free(worker_q26_tx_result *r)
{if(r)memset(r,0,sizeof *r);}
__attribute__((weak)) int worker_dictionary_correction_render(
    const worker_q26_tx_result *r,unsigned char *p,size_t cap,size_t *out)
{(void)r;(void)p;(void)cap;(void)out;return -1;}
__attribute__((weak)) int worker_dictionary_correction_render_schema2(
    const worker_q26_tx_result *r,unsigned char *p,size_t cap,size_t *out)
{(void)r;(void)p;(void)cap;(void)out;return -1;}
/* fixture-only identity seeding hook (not part of the proposed API) */
__attribute__((weak)) int worker_q26_tx_test_seed_identity(
    host_session *s,const atok_text *paths,int count,uint32_t published,
    const worker_dictionary_ops *ops)
{(void)s;(void)paths;(void)count;(void)published;(void)ops;return 0;}

/* ------------------------------------------------------------------ */
/* provider fixture data                                              */
/* ------------------------------------------------------------------ */
#define MAXP 6
static const char *prov_path[MAXP]={"/D0.DRT","/D1.DRT","/D2.DRT","/D3.DRT","/X.DRT","/Y.DRT"};
static const char *prov_name[MAXP]={"D0","D1","D2","D3","XX","YY"};
static const char *prov_body[MAXP]={"B0","B1","B2","B3","BX","BY"};
static atok_text g_path[MAXP],g_name[MAXP],g_body[MAXP];
static int g_slot_prov[MAXP];          /* metadata slot -> provider */
static int g_nslots;

static host_session g_s;
static atok_adapter *g_ad;

static int g_select_calls,g_restore_calls,g_send_calls,g_output_events;
static int g_republish_calls;
static int g_fail_select_provider=-1,g_fail_restore,g_commit_for=-1;
static int g_heading_drift;
static int g_profile_fail;
static int g_detail_only_verify;
static int g_span_scope_calls,g_resource_scope_calls;
static int g_span_scope_active,g_resource_scope_active;
static host_correction_capture g_cap;

/* ------------------------------------------------------------------ */
/* text helpers                                                       */
/* ------------------------------------------------------------------ */
static void own_text(atok_text *t,const char *ascii)
{
    size_t n=strlen(ascii);
    t->data=calloc(n+1,sizeof(UTFCHAR));
    if(!t->data)abort();
    for(size_t i=0;i<n;i++)t->data[i]=(UTFCHAR)(unsigned char)ascii[i];
    t->length=n;
}
static int utf16_valid(const UTFCHAR *p,size_t n)
{
    if(!p||!n)return 0;
    for(size_t i=0;i<n;i++) {
        uint32_t c=p[i];
        if(!c)return 0;
        if(c>=0xd800&&c<=0xdbff) {
            if(++i>=n||p[i]<0xdc00||p[i]>0xdfff)return 0;
        } else if(c>=0xdc00&&c<=0xdfff)return 0;
    }
    return 1;
}
static int text_same(const atok_text *a,const atok_text *b)
{
    return a&&b&&a->length==b->length&&
        (!a->length||(a->data&&b->data&&!memcmp(a->data,b->data,a->length*sizeof(UTFCHAR))));
}
static int text_matches(const atok_text *t,const char *ascii)
{
    if(!t)return 0;
    size_t n=strlen(ascii);
    if(t->length!=n)return 0;
    for(size_t i=0;i<n;i++)if(!t->data||t->data[i]!=(UTFCHAR)(unsigned char)ascii[i])return 0;
    return 1;
}
/* ------------------------------------------------------------------ */
/* fake worker_dictionary_ops                                         */
/* ------------------------------------------------------------------ */
static int op_valid_text(const atok_text *t)
{
    if(!t||t->length>32768||(t->length&&!t->data))return 0;
    if(!t->length)return 1;
    return utf16_valid(t->data,t->length);
}
static int op_text_equal(const atok_text *a,const atok_text *b){return text_same(a,b);}
static int op_copy_text(const atok_text *s,atok_text *d)
{
    if(!s||!d||s->length>32768||(s->length&&!s->data)||!utf16_valid(s->data,s->length))return -1;
    d->data=calloc(s->length+1,sizeof(UTFCHAR));
    if(!d->data)return -1;
    if(s->length)memcpy(d->data,s->data,s->length*sizeof(UTFCHAR));
    d->length=s->length;return 0;
}
static int op_read_title(atok_text *n,const atok_text *p)
{
    (void)p;free(n->data);own_text(n,"TT");return 1;
}
static uint64_t op_detail_hash(const atok_adapter *a){(void)a;return UINT64_C(1);}
static int op_diag(void){return 0;}
static uint32_t op_request_id(void){static uint32_t id=1;return id++;}
static int op_send_audio(uint32_t s,const char *d,uint32_t k,uint32_t f,
                         const unsigned char *p,size_t n)
{(void)s;(void)d;(void)k;(void)f;(void)p;(void)n;g_send_calls++;return 0;}
static int op_send_message_placeholder=0;
static void op_send_message(uint32_t t,uint32_t s,const void *p,uint32_t n)
{(void)t;(void)s;(void)p;(void)n;g_send_calls++;op_send_message_placeholder++;}
static char *op_utf8(const UTFCHAR *s,size_t n)
{
    char *p=malloc(n+1);if(!p)return NULL;
    for(size_t i=0;i<n;i++){if(s[i]>0x7f){free(p);return NULL;}p[i]=(char)s[i];}
    p[n]=0;return p;
}
static int op_read_profile(dicset_profile **p,int native){(void)native;if(g_profile_fail)return -1;*p=(dicset_profile *)1;return 0;}
static worker_dictionary_ops g_ops;

/* ------------------------------------------------------------------ */
/* fake host layer (host_* referenced by worker_dictionary.c)         */
/* ------------------------------------------------------------------ */
int host_native_mode(void){return 0;}
host_session *host_slot(int index){return index==0?&g_s:NULL;}
host_session *host_find(uint32_t id){return id==g_s.id?&g_s:NULL;}

void host_current_span_scope(uint32_t id,int active)
{(void)id;g_span_scope_calls++;g_span_scope_active=active;}
void host_current_span_resource_scope(uint32_t id,const IMText *path,int active)
{(void)id;(void)path;g_resource_scope_calls++;g_resource_scope_active=active;}

int host_basic_dictionary_prepare(uint32_t a,uint32_t b,uint32_t c)
{(void)a;(void)b;(void)c;return -1;}
int host_basic_dictionary_availability(uint32_t a,uint32_t b,uint32_t c,IMAuxDrawCallbackStruct **d)
{(void)a;(void)b;(void)c;(void)d;return -1;}
int host_basic_dictionary_search(uint32_t a,uint32_t b,uint32_t c,IMText *d)
{(void)a;(void)b;(void)c;(void)d;return -1;}
int host_basic_dictionary_select(uint32_t id,uint32_t ordinal,uint32_t sequence,
                                 int dictionary_index,IMText *path)
{
    (void)id;(void)sequence;(void)path;
    if(ordinal!=0||dictionary_index<0||dictionary_index>=g_ad->electronic_count)return -1;
    g_ad->electronic_selected=dictionary_index;
    g_ad->electronic_body=g_body[g_slot_prov[dictionary_index]];
    ++g_ad->electronic_metadata_revision;
    ++g_ad->electronic_body_revision;
    return 0;
}

static int raw_values[9];
static IMText raw_strings[3];
static IMAuxDrawCallbackStruct raw_reply;
int host_aux_get(uint32_t a,int b,int c,const int *d,int e,IMText *f,IMAuxDrawCallbackStruct **g)
{
    if(a!=7||b!=1||c!=7||!d||d[4]!=1||d[5]!=4||d[6]!=0||e!=1||
       !f||f[0].encoding!=UTF16_CODESET||!g)return -1;
    raw_values[0]=9;raw_values[1]=1;raw_values[2]=(int)0x8c300011u;raw_values[3]=d[3];
    raw_values[4]=1;raw_values[5]=4;raw_values[6]=0;raw_values[7]=0;raw_values[8]=1;
    raw_strings[0]=f[0];raw_strings[1]=(IMText){.encoding=UTF16_CODESET};
    raw_strings[2]=(IMText){.encoding=UTF16_CODESET};
    raw_reply=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,9,raw_values,3,raw_strings};
    *g=&raw_reply;return 0;
}
void host_aux_get_done(uint32_t a){(void)a;}
int host_readonly_begin(uint32_t a){return a==0x8c200011u?0:-1;}
int host_readonly_end(void){return 0;}

/* ipc unit stubs */
void wire_put(unsigned char *p,uint32_t v){p[0]=(unsigned char)(v>>24);p[1]=(unsigned char)(v>>16);
    p[2]=(unsigned char)(v>>8);p[3]=(unsigned char)v;}
void rawdic_result_free(rawdic_result *r)
{
    if(!r)return;
    for(size_t i=0;i<r->count;i++){free(r->items[i].text);free(r->items[i].data);}
    free(r->items);*r=(rawdic_result){0};
}
void dicset_profile_free(dicset_profile *p){(void)p;}

/* saved [辞書引き] profile fake: slots 日本語辞書１..３ → D2,D0,D1.  D3 and the
 * disabled providers are not configured (unmatched tail). */
static int slot_key(char *out,const char *prefix,int slot)
{
    size_t n=strlen(prefix);
    memcpy(out,prefix,n);
    size_t k=n;
    if(slot>=10){out[k++]=(char)0xef;out[k++]=(char)0xbc;out[k++]=(char)(0x90+slot/10);}
    out[k++]=(char)0xef;out[k++]=(char)0xbc;out[k++]=(char)(0x90+slot%10);
    out[k]=0;return 0;
}
int dicset_profile_edict_value(const dicset_profile *p,const char *key,
                               const char **flag,const char **basename)
{
    (void)p;
    static const char *names[3]={"D2.DRT","D0.DRT","D1.DRT"};
    static const char *prefixes[2]={"日本語辞書","英語辞書"};
    for(int lang=0;lang<2;lang++)for(int slot=1;slot<=30;slot++) {
        char want[64];
        slot_key(want,prefixes[lang],slot);
        if(strcmp(want,key))continue;
        if(lang==0&&slot<=3){*flag="ON";*basename=names[slot-1];return 0;}
        *flag="ON";*basename="";return 0;
    }
    *flag="";*basename="";return 0;
}

/* ------------------------------------------------------------------ */
/* fake host correction layer (mirrors le_host.c decision semantics)  */
/* ------------------------------------------------------------------ */
static void clear_capture_text(atok_text *t)
{free(t->data);t->data=NULL;t->length=0;}
static int copy_capture_text(atok_text *d,const atok_text *s)
{
    if(!s||s->length>SIZE_MAX/sizeof(UTFCHAR)||
       (s->length&&(!s->data||!utf16_valid(s->data,s->length))))return -1;
    if(!s->length){d->data=NULL;d->length=0;return 0;}
    d->data=malloc((s->length?s->length:1)*sizeof(UTFCHAR));
    if(!d->data)return -1;
    if(s->length)memcpy(d->data,s->data,s->length*sizeof(UTFCHAR));
    d->length=s->length;return 0;
}
static uint64_t display_hash(const atok_adapter *a)
{
    uint64_t h=1469598103934665603ULL;
    #define MIX(v) do{h^=(uint64_t)(v);h*=1099511628211ULL;}while(0)
    MIX(a->visible);MIX(a->total);MIX(a->ordinal);MIX(a->page_ordinal);
    MIX(a->page_count);MIX(a->page_start);
    for(int i=0;i<9;i++) {
        const atok_text *texts[2]={&a->candidates[i],&a->comments[i]};
        for(int k=0;k<2;k++) {
            const atok_text *t=texts[k];
            MIX(t->length);
            if(t->length>4096||(!t->data&&t->length))return 0;
            for(size_t j=0;j<t->length;j++)MIX(t->data[j]);
        }
    }
    #undef MIX
    return h;
}

int host_correction_capture_begin(host_session *s,host_correction_capture *c)
{
    if(!s||!c||c->active||!s->id||host_find(s->id)!=s)return -1;
    atok_adapter *a=&s->ui;
    if(!a->focused||a->visible||a->total||a->ordinal||a->page_count||a->page_ordinal||a->page_start||
       a->preedit.length<2||!a->preedit.data||!a->preedit_feedback||a->caret<0||
        (a->electronic_lookup_prefix.length&&!a->electronic_lookup_prefix.data)||
       a->electronic_count<1||a->electronic_count>HOST_CORRECTION_MAX_DICTS||
       a->electronic_selected<0||a->electronic_selected>=a->electronic_count||
       !a->electronic_raw_enabled[a->electronic_selected]||
       !atok_adapter_current_span_cache_fresh(a,0))return -1;
    memset(c,0,sizeof *c);
    c->session_id=s->id;c->focused=a->focused;c->caret=a->caret;
    c->key_generation=a->electronic_key_generation;c->key_selected=a->electronic_key_selected;
    c->metadata_revision=a->electronic_metadata_revision;c->body_revision=a->electronic_body_revision;
    c->selected_at_capture=a->electronic_selected;
    c->display_hash=display_hash(a);
    if(!c->display_hash)return -1;
    if(copy_capture_text(&c->original_path,&a->electronic_paths[a->electronic_selected])<0||
       copy_capture_text(&c->original_heading,&a->electronic_heading)<0||
       copy_capture_text(&c->original_body,&a->electronic_body)<0||
       copy_capture_text(&c->original_prefix,&a->electronic_lookup_prefix)<0||
       copy_capture_text(&c->preedit,&a->preedit))goto fail;
    c->feedback_count=a->preedit.length;
    if(c->feedback_count>SIZE_MAX/sizeof(*c->feedback))goto fail;
    c->feedback=malloc(c->feedback_count*sizeof(*c->feedback));
    if(!c->feedback)goto fail;
    memcpy(c->feedback,a->preedit_feedback,c->feedback_count*sizeof(*c->feedback));
    size_t reverse_span=0;
    while(reverse_span<c->feedback_count&&c->feedback[reverse_span]==1u)++reverse_span;
    if(!reverse_span||reverse_span==c->feedback_count)goto fail;
    if(reverse_span<c->preedit.length&&c->preedit.data[reverse_span-1]>=0xd800&&
       c->preedit.data[reverse_span-1]<=0xdbff&&c->preedit.data[reverse_span]>=0xdc00&&
       c->preedit.data[reverse_span]<=0xdfff)goto fail;
    for(size_t i=reverse_span;i<c->feedback_count;i++)if(c->feedback[i]!=2u)goto fail;
     if(c->original_prefix.length>reverse_span||
        (c->original_prefix.length&&memcmp(c->original_prefix.data,c->preedit.data,
                                           c->original_prefix.length*sizeof(UTFCHAR))))goto fail;
     if(!c->original_prefix.length&&
        (!c->original_heading.length||!c->original_heading.data||
         !c->original_body.length||!c->original_body.data||
         c->original_heading.length>reverse_span||
         memcmp(c->original_heading.data,c->preedit.data,
                c->original_heading.length*sizeof(UTFCHAR))))goto fail;
    for(int i=0;i<a->electronic_count;i++)if(a->electronic_raw_enabled[i]) {
        if(!a->electronic_paths[i].length||!a->electronic_paths[i].data)goto fail;
        int dup=0;
        for(int j=0;j<c->allowed_count;j++)if(text_same(&c->allowed_paths[j],&a->electronic_paths[i])){dup=1;break;}
        if(!dup) {
            if(copy_capture_text(&c->allowed_paths[c->allowed_count],&a->electronic_paths[i])<0)goto fail;
            c->allowed_count++;
        }
    }
    if(!c->allowed_count||!atok_adapter_current_span_cache_fresh(a,1))goto fail;
    c->active=1;return 0;
fail:
    host_correction_clear(c);
    return -1;
}

void host_correction_clear(host_correction_capture *c)
{
    if(!c)return;
    clear_capture_text(&c->original_path);clear_capture_text(&c->original_heading);
    clear_capture_text(&c->original_body);clear_capture_text(&c->original_prefix);
    clear_capture_text(&c->preedit);
    for(int i=0;i<HOST_CORRECTION_MAX_DICTS;i++)clear_capture_text(&c->allowed_paths[i]);
    free(c->feedback);c->feedback=NULL;c->feedback_count=0;
    c->allowed_count=0;c->active=0;
}
void host_correction_abort(host_session *s,host_correction_capture *c)
{(void)s;host_correction_clear(c);}

static int fake_input_equal(const host_session *s,const host_correction_capture *c)
{
    const atok_adapter *a=&s->ui;
    return a->focused==c->focused&&a->caret==c->caret&&
        a->preedit.length==c->preedit.length&&a->preedit.data&&
        !memcmp(a->preedit.data,c->preedit.data,c->preedit.length*sizeof(UTFCHAR))&&
        a->preedit_feedback&&a->preedit_feedback&&
        !memcmp(a->preedit_feedback,c->feedback,c->feedback_count*sizeof(uint32_t))&&
        a->electronic_key_generation==c->key_generation&&
        a->electronic_key_selected==c->key_selected&&!a->electronic_key_active&&
        !a->visible&&!a->total&&!a->ordinal&&!a->page_count&&!a->page_ordinal&&!a->page_start&&
        a->electronic_count>0&&a->electronic_count<=HOST_CORRECTION_MAX_DICTS&&
        a->electronic_selected>=0&&a->electronic_selected<a->electronic_count;
}
static int fake_resolve(const atok_adapter *a,const atok_text *path)
{
    int found=-1;
    if(!path||!path->data||!path->length)return -1;
    for(int i=0;i<a->electronic_count;i++) {
        if(!a->electronic_raw_enabled[i]||!text_same(&a->electronic_paths[i],path))continue;
        if(found>=0)return -1;
        found=i;
    }
    return found;
}
static int fake_move(host_session *s,host_correction_capture *c,uint32_t seq,
                     const atok_text *path,int restore)
{
    if(!s||!c||!c->active||!seq||host_find(s->id)!=s||s->id!=c->session_id||
       !fake_input_equal(s,c))return -1;
    atok_adapter *a=&s->ui;
    int target=fake_resolve(a,path);
    if(target<0)return -1;
    if(a->electronic_selected==target&&text_same(&a->electronic_paths[target],path)&&
       (restore||utf16_valid(a->electronic_body.data,a->electronic_body.length)))return 0;
    int provider=g_slot_prov[target];
    if(g_fail_select_provider>=0&&provider==g_fail_select_provider&&!restore)return -1;
    if(g_fail_restore&&restore)return -1;
    unsigned m0=a->electronic_metadata_revision,b0=a->electronic_body_revision;
    uint64_t kg=a->electronic_key_generation;
    int ks=a->electronic_key_selected;
    /* simulate the fixed LE select: the target slot becomes selected and its
     * provider body is republished with new revisions. */
    a->electronic_selected=target;
    a->electronic_body=g_body[provider];
    if(g_heading_drift) {
        free(a->electronic_heading.data);
        a->electronic_heading=g_body[provider];
    }
    if(g_commit_for>=0&&provider==g_commit_for) {
        static UTFCHAR commit_units[3];
        commit_units[0]='C';commit_units[1]='X';
        IMText commit={.encoding=UTF16_CODESET,.char_length=2};
        commit.text.utf_chars=commit_units;
        a->output(a->user,ATOK_COMMIT,&commit);
    }
    ++a->electronic_metadata_revision;
    ++a->electronic_body_revision;
    int ok=fake_input_equal(s,c)&&
        a->electronic_key_generation==kg&&a->electronic_key_selected==ks&&
        a->electronic_metadata_revision>m0&&a->electronic_body_revision>b0&&
        a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
        a->electronic_raw_enabled[a->electronic_selected]&&
        text_same(&a->electronic_paths[a->electronic_selected],path)&&
        utf16_valid(a->electronic_body.data,a->electronic_body.length);
    return ok?0:-1;
}

int host_correction_select(host_session *s,host_correction_capture *c,uint32_t seq,const IMText *pt)
{
    g_select_calls++;
    if(!pt||pt->encoding!=UTF16_CODESET||pt->char_length<=0||!pt->text.utf_chars)return -1;
    atok_text requested={(UTFCHAR *)pt->text.utf_chars,(size_t)pt->char_length};
    if(!utf16_valid(requested.data,requested.length))return -1;
    int allowed=-1;
    if(c&&c->active)for(int i=0;i<c->allowed_count;i++)
        if(text_same(&requested,&c->allowed_paths[i])){allowed=i;break;}
    if(allowed<0)return -1; /* only providers observed at capture may be selected */
    return fake_move(s,c,seq,&c->allowed_paths[allowed],0);
}
int host_correction_restore(host_session *s,host_correction_capture *c,uint32_t seq)
{
    g_restore_calls++;
    if(!c||!c->active)return -1;
    return fake_move(s,c,seq,&c->original_path,1);
}
int host_correction_republish(host_session *s,host_correction_capture *c,
                              uint32_t ordinal,uint32_t seq)
{ (void)s;(void)c;(void)ordinal;(void)seq;g_republish_calls++;return 0; }

host_correction_result host_correction_verify(const host_session *s,const host_correction_capture *c,int output_seen)
{
    if(g_detail_only_verify)return HOST_CORRECTION_DETAIL_ONLY;
    if(!s||!c||!c->active||s->id!=c->session_id||
       !c->preedit.data||!c->feedback||!c->feedback_count||
       c->preedit.length!=c->feedback_count||!c->original_path.data||
        !c->original_heading.data||!c->original_body.data||
        (c->original_prefix.length&&!c->original_prefix.data))
        return HOST_CORRECTION_ERROR;
    if(host_find(s->id)!=s)return HOST_CORRECTION_ERROR;
    if(output_seen)return HOST_CORRECTION_OUTPUT_SEEN;
    const atok_adapter *a=&s->ui;
    if(a->focused!=c->focused||a->caret!=c->caret||a->preedit.length!=c->preedit.length||
       !a->preedit.data||memcmp(a->preedit.data,c->preedit.data,c->preedit.length*sizeof(UTFCHAR))||
       !a->preedit_feedback||memcmp(a->preedit_feedback,c->feedback,c->feedback_count*sizeof(uint32_t))||
       a->electronic_key_generation!=c->key_generation||a->electronic_key_selected!=c->key_selected||
       a->electronic_key_active)return HOST_CORRECTION_INPUT_UNPROVEN;
    if(a->electronic_metadata_revision<c->metadata_revision||
       a->electronic_body_revision<c->body_revision)return HOST_CORRECTION_INPUT_UNPROVEN;
    int selected_path_matches=0;
    if(a->electronic_count>=1&&a->electronic_count<=HOST_CORRECTION_MAX_DICTS&&
       a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
       a->electronic_paths[a->electronic_selected].data&&
       text_same(&a->electronic_paths[a->electronic_selected],&c->original_path))
        selected_path_matches=1;
    if(!selected_path_matches)return HOST_CORRECTION_INPUT_UNPROVEN;
    if(a->visible||a->total||a->ordinal||a->page_count||a->page_ordinal||a->page_start||
       !a->electronic_raw_enabled[a->electronic_selected])return HOST_CORRECTION_DETAIL_ONLY;
    if(display_hash(a)!=c->display_hash)return HOST_CORRECTION_DETAIL_ONLY;
    if(!text_same(&a->electronic_body,&c->original_body)||
       !text_same(&a->electronic_heading,&c->original_heading)||
       !text_same(&a->electronic_lookup_prefix,&c->original_prefix))return HOST_CORRECTION_DETAIL_ONLY;
    return HOST_CORRECTION_EXACT;
}

/* adapter output callback: mirrors main.c gating — output observed while a
 * dictionary query scope is active is recorded there and dropped. */
static void fake_output(void *user,atok_output_kind kind,const void *data)
{
    (void)user;(void)kind;(void)data;
    g_output_events++;
    if(worker_dictionary_query_active())worker_dictionary_note_output();
}

/* ------------------------------------------------------------------ */
/* setup / mode helpers                                               */
/* ------------------------------------------------------------------ */
static void apply_metadata(int nslots,const int *slot_to_prov,const int *raw,const int *name_len_override)
{
    g_nslots=nslots;
    for(int i=0;i<nslots;i++)g_slot_prov[i]=slot_to_prov[i];
    memset(&g_s,0,sizeof g_s);
    g_s.id=7;
    atok_adapter_init(&g_s.ui,fake_output,&g_s);
    g_ad=&g_s.ui;
    g_ad->focused=1;
    g_ad->caret=0;
    own_text(&g_ad->preedit,"ab");
    g_ad->preedit_feedback=calloc(2,sizeof(uint32_t));
    if(!g_ad->preedit_feedback)abort();
    g_ad->preedit_feedback[0]=1;g_ad->preedit_feedback[1]=2;
    own_text(&g_ad->electronic_heading,"ax");
    own_text(&g_ad->electronic_lookup_prefix,"a");
    g_ad->electronic_count=nslots;
    for(int i=0;i<nslots;i++) {
        int p=slot_to_prov[i];
        g_ad->electronic_paths[i]=g_path[p];
        g_ad->electronic_names[i]=g_name[p];
        g_ad->electronic_raw_enabled[i]=raw[i];
        if(name_len_override)g_ad->electronic_names[i].length=(size_t)name_len_override[i];
    }
    g_ad->electronic_metadata_revision=10;
    g_ad->electronic_body_revision=20;
    worker_dictionary_identity_clear(0);
}
static void select_provider(int provider)
{
    for(int i=0;i<g_nslots;i++)if(g_slot_prov[i]==provider) {
        g_ad->electronic_selected=i;
        g_ad->electronic_body=g_body[provider];
        return;
    }
    abort();
}
static void rotate_slots(const int *slot_to_prov)
{
    for(int i=0;i<g_nslots;i++) {
        int p=slot_to_prov[i];
        g_slot_prov[i]=p;
        g_ad->electronic_paths[i]=g_path[p];
        g_ad->electronic_names[i]=g_name[p];
    }
}
static void arm_and_capture(const char *mode)
{
    atok_adapter_key_transaction_begin(g_ad);
    g_ad->electronic_key_observed=7;
    atok_adapter_key_transaction_finish(g_ad,1);
    int rc=host_correction_capture_begin(&g_s,&g_cap);
    if(rc!=0) {fprintf(stderr,"fixture setup failed: capture_begin rc=%d (%s)\n",rc,mode);exit(2);}
    if(atok_adapter_current_span_cache_fresh(g_ad,0)) {
        fprintf(stderr,"fixture setup failed: KEY grant not consumed by capture\n");exit(2);
    }
}
static int red(const char *mode,const char *what,int rc)
{
    fprintf(stderr,"RED %s: %s (rc=%d select=%d restore=%d send=%d output=%d republish=%d)\n",
            mode,what,rc,g_select_calls,g_restore_calls,g_send_calls,g_output_events,
            g_republish_calls);
    return 1;
}
static void reset_globals(void)
{
    g_select_calls=g_restore_calls=g_send_calls=g_output_events=0;
    g_republish_calls=0;
    g_fail_select_provider=-1;g_fail_restore=0;g_commit_for=-1;
    g_heading_drift=0;
    g_profile_fail=0;g_detail_only_verify=0;
    g_span_scope_calls=g_resource_scope_calls=0;
    g_span_scope_active=g_resource_scope_active=0;
}
static int expect_empty(const char *mode,worker_q26_tx_result *r)
{
    if(r->entry_count||r->title.data||r->reserved_omissions)
        return red(mode,"failed run left a partial result",0);
    for(int i=0;i<HOST_CORRECTION_MAX_DICTS;i++)
        if(r->entries[i].name.data||r->entries[i].body.data||r->entries[i].resources)
            return red(mode,"failed run left owned entry buffers",0);
    return 0;
}
static int expect_post(const char *mode,worker_q26_tx_result *r,int want_rc)
{
    if(worker_dictionary_query_active())return red(mode,"outer output scope left active",want_rc);
    if(g_span_scope_calls||g_resource_scope_calls)
        return red(mode,"Stage 1 opened a host span/resource scope",want_rc);
    if(g_span_scope_active||g_resource_scope_active)
        return red(mode,"host scope left active",want_rc);
    if(g_send_calls)return red(mode,"transaction produced transport output",want_rc);
    if(want_rc!=WORKER_Q26_TX_OK&&expect_empty(mode,r))return 1;
    if(!g_cap.active)return red(mode,"transaction cleared the capture it does not own",want_rc);
    host_correction_abort(&g_s,&g_cap);
    if(g_cap.active)return red(mode,"host_correction_abort did not clear the capture",want_rc);
    return 0;
}

/* ------------------------------------------------------------------ */
/* modes                                                              */
/* ------------------------------------------------------------------ */
static int check_order_expectations(const char *mode,worker_q26_tx_result *r,
                                    const char **ids,const char **names,const char **bodies,int n)
{
    if((int)r->entry_count!=n)return red(mode,"entry_count is not the raw-enabled provider count",0);
    for(int i=0;i<n;i++) {
        if(strcmp(r->entries[i].public_id,ids[i]))
            return red(mode,"public id is not the stable settings/identity position",0);
        int link_index=-1;
        if(worker_dictionary_parse_electronic_id(r->entries[i].public_id,&link_index))
            return red(mode,"display-only identity parsed as a q19 link identity",0);
        if(!text_matches(&r->entries[i].name,names[i]))
            return red(mode,"display order is not the saved [辞書引き]/identity order",0);
        if(!text_matches(&r->entries[i].body,bodies[i]))
            return red(mode,"body is not the owned copy of that provider",0);
        if(!r->entries[i].owned_path.data||!r->entries[i].owned_path.length)
            return red(mode,"display identity lacks its owned path binding",0);
        int provider=-1;
        for(int p=0;p<MAXP;p++)if(!strcmp(prov_name[p],names[i]))provider=p;
        if(provider<0&&!strcmp(names[i],"TT"))provider=3;
        if(provider<0||!text_same(&r->entries[i].owned_path,&g_path[provider]))
            return red(mode,"display identity path binding targets another provider",0);
        if(r->entries[i].resource_count!=0||r->entries[i].resources)
            return red(mode,"Stage 1 attached resources",0);
    }
    return 0;
}

static int mode_order(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"multi-provider transaction did not succeed",rc);
    const char *ids[4]={"span-only:0","span-only:1","span-only:2","span-only:3"};
    const char *names[4]={"D2","D0","D1","D3"};
    const char *bodies[4]={"B2","B0","B1","B3"};
    if(check_order_expectations(mode,&r,ids,names,bodies,4))return 1;
    if(g_select_calls!=4)return red(mode,"unexpected number of LE selects",rc);
    if(g_restore_calls!=0)return red(mode,"restore was not short-circuited when the original provider was re-selected in order",rc);
    if(expect_post(mode,&r,rc))return 1;
    worker_dictionary_correction_result_free(&r);
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_empty_prefix(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    g_ad->electronic_heading.length=1;
    free(g_ad->electronic_lookup_prefix.data);
    g_ad->electronic_lookup_prefix.data=NULL;
    g_ad->electronic_lookup_prefix.length=0;
    arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    const char *ids[4]={"span-only:0","span-only:1","span-only:2","span-only:3"};
    const char *names[4]={"D2","D0","D1","D3"};
    const char *bodies[4]={"B2","B0","B1","B3"};
    if(rc!=WORKER_Q26_TX_OK||check_order_expectations(mode,&r,ids,names,bodies,4))
        return red(mode,"empty-prefix transaction failed",rc);
    if(expect_post(mode,&r,rc))return 1;
    worker_dictionary_correction_result_free(&r);
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_empty_prefix_drift(const char *mode,int input_change)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    g_ad->electronic_heading.length=1;
    free(g_ad->electronic_lookup_prefix.data);
    g_ad->electronic_lookup_prefix.data=NULL;
    g_ad->electronic_lookup_prefix.length=0;
    arm_and_capture(mode);
    if(input_change)g_ad->preedit.data[0]='z';
    else {
        g_ad->electronic_lookup_prefix.data=calloc(2,sizeof(UTFCHAR));
        if(!g_ad->electronic_lookup_prefix.data)return red(mode,"prefix allocation failed",-1);
        g_ad->electronic_lookup_prefix.data[0]='a';
        g_ad->electronic_lookup_prefix.length=1;
    }
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    int expected=input_change?WORKER_Q26_TX_UNPROVEN:WORKER_Q26_TX_DETAIL_ONLY;
    if(rc!=expected||r.entry_count||(input_change&&g_select_calls)||
       (!input_change&&g_republish_calls)||
       worker_dictionary_query_active())
        return red(mode,"empty-prefix drift was not safely rejected",
                   rc);
    worker_dictionary_correction_result_free(&r);
    if(!input_change)printf("GREEN %s republish_calls=%d\n",mode,g_republish_calls);
    else printf("GREEN %s\n",mode);
    return 0;
}

static int mode_rotate(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    worker_q26_tx_result first={0},second={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&first);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"first transaction did not succeed",rc);
    host_correction_abort(&g_s,&g_cap);
    if(worker_dictionary_query_active())return red(mode,"scope left active after first run",rc);
    /* LE slot rotation: D3,D1,D0,D2 in slots 0..3; D3 remains selected */
    int rot[4]={3,1,0,2};
    rotate_slots(rot);
    g_ad->electronic_selected=0;
    g_ad->electronic_body=g_body[3];
    arm_and_capture(mode);
    rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&second);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"transaction after slot rotation did not succeed",rc);
    if(first.entry_count!=second.entry_count)
        return red(mode,"entry count changed after slot rotation",rc);
    for(uint32_t i=0;i<first.entry_count;i++) {
        if(strcmp(first.entries[i].public_id,second.entries[i].public_id))
            return red(mode,"public id followed the raw slot rotation",rc);
        if(!text_same(&first.entries[i].name,&second.entries[i].name))
            return red(mode,"provider name followed the raw slot rotation",rc);
        if(!text_same(&first.entries[i].body,&second.entries[i].body))
            return red(mode,"body copy changed after slot rotation",rc);
    }
    if(expect_post(mode,&second,rc))return 1;
    worker_dictionary_correction_result_free(&first);
    worker_dictionary_correction_result_free(&second);
    printf("GREEN %s\n",mode);
    return 0;
}

static int seed_identity_6(void)
{
    /* identity table: [D2,D0,X,D1,Y,D3] — q19-style gapped ids */
    int prov[6]={2,0,4,1,5,3};
    atok_text paths[6];
    for(int i=0;i<6;i++)paths[i]=g_path[prov[i]];
    return worker_q26_tx_test_seed_identity(&g_s,paths,6,0x3F,&g_ops);
}

static int mode_identity_gap(const char *mode)
{
    int slots[6]={0,1,2,3,4,5},raw[6]={1,1,1,1,0,0};
    apply_metadata(6,slots,raw,NULL);
    select_provider(3);
    if(seed_identity_6()!=0)return red(mode,"identity seeding hook did not apply",0);
    arm_and_capture(mode);
    worker_q26_tx_result first={0},second={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&first);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"identity transaction did not succeed",rc);
    const char *ids[4]={"span-only:0","span-only:1","span-only:2","span-only:3"};
    const char *names[4]={"D2","D0","D1","D3"};
    const char *bodies[4]={"B2","B0","B1","B3"};
    if(check_order_expectations(mode,&first,ids,names,bodies,4))return 1;
    host_correction_abort(&g_s,&g_cap);
    int rot[6]={3,1,0,2,4,5};
    rotate_slots(rot);
    g_ad->electronic_selected=0;
    g_ad->electronic_body=g_body[3];
    arm_and_capture(mode);
    rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&second);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"identity transaction after rotation did not succeed",rc);
    if(check_order_expectations(mode,&second,ids,names,bodies,4))return 1;
    if(expect_post(mode,&second,rc))return 1;
    worker_dictionary_correction_result_free(&first);
    worker_dictionary_correction_result_free(&second);
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_identity_partial(const char *mode)
{
    int slots[6]={0,1,2,3,4,5},raw[6]={1,1,1,1,0,0};
    apply_metadata(6,slots,raw,NULL);
    select_provider(3);
    /* A partial q19 publication must not constrain the display-only namespace. */
    int prov[3]={2,0,3};
    atok_text paths[3];
    for(int i=0;i<3;i++)paths[i]=g_path[prov[i]];
    if(worker_q26_tx_test_seed_identity(&g_s,paths,3,0x0F,&g_ops)!=0)
        return red(mode,"identity seeding hook did not apply",0);
    arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"display-only transaction depended on partial q19 identity",rc);
    const char *ids[4]={"span-only:0","span-only:1","span-only:2","span-only:3"};
    const char *names[4]={"D2","D0","D1","D3"};
    const char *bodies[4]={"B2","B0","B1","B3"};
    if(check_order_expectations(mode,&r,ids,names,bodies,4))return 1;
    if(expect_post(mode,&r,rc))return 1;
    worker_dictionary_correction_result_free(&r);
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_dup_path(const char *mode)
{
    /* slot 4 repeats provider D3: two raw-enabled slots carry the same path */
    int slots[5]={0,1,2,3,3},raw[5]={1,1,1,1,1};
    apply_metadata(5,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_STALE)return red(mode,"ambiguous duplicate path was not rejected STALE",rc);
    if(g_select_calls)return red(mode,"ambiguous path attempted an LE select",rc);
    if(g_ad->electronic_metadata_revision!=10||g_ad->electronic_body_revision!=20)
        return red(mode,"ambiguous path mutated LE revisions",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_select_fail(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    g_fail_select_provider=1; /* D1's select is rejected */
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_SELECT_FAILED)return red(mode,"select failure was not classified SELECT_FAILED",rc);
    if(g_select_calls!=3)return red(mode,"select failure was not local to the failed provider",rc);
    if(g_restore_calls!=1)return red(mode,"restore was not attempted after select failure",rc);
    if(g_ad->electronic_selected!=3||!text_same(&g_ad->electronic_body,&g_body[3]))
        return red(mode,"original provider/body was not preserved after select failure",rc);
    if(!text_matches(&g_ad->preedit,"ab"))return red(mode,"preedit changed on select failure",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_restore_fail(const char *mode)
{
    /* Original D2 is visited first, then the ordered scan ends on D3, so
     * restoring the original path is genuinely required. */
    int slots[6]={0,1,2,3,4,5},raw[6]={1,1,1,1,0,0};
    apply_metadata(6,slots,raw,NULL);
    select_provider(2);
    arm_and_capture(mode);
    g_fail_restore=1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_UNPROVEN)return red(mode,"failed restore with a different provider was not classified UNPROVEN",rc);
    if(g_restore_calls!=1)return red(mode,"restore was not attempted",rc);
    if(g_select_calls!=3)return red(mode,"unexpected number of LE selects",rc);
    if(!text_matches(&g_ad->preedit,"ab"))return red(mode,"preedit changed on restore failure",rc);
    if(g_ad->electronic_key_generation==0||g_ad->electronic_key_active)
        return red(mode,"KEY generation state was disturbed by restore failure",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_input_drift(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    g_ad->preedit.data[1]='c';
    g_ad->preedit_feedback[1]=3;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_UNPROVEN)return red(mode,"input drift was not classified UNPROVEN",rc);
    if(g_select_calls||g_restore_calls)return red(mode,"input drift attempted an LE operation",rc);
    if(g_ad->electronic_metadata_revision!=10)return red(mode,"input drift mutated LE revisions",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_body_alias(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    /* same selected raw index, but the published body now belongs to D1 */
    g_ad->electronic_body=g_body[1];
    ++g_ad->electronic_body_revision;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_UNPROVEN)return red(mode,"same-index/different-body was accepted",rc);
    if(g_select_calls||g_restore_calls)return red(mode,"aliased body attempted an LE operation",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_output_seen(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    g_commit_for=1; /* D1's select publishes a COMMIT through the LE callback */
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_OUTPUT_SEEN)return red(mode,"observed COMMIT was not classified OUTPUT_SEEN",rc);
    if(g_output_events!=1)return red(mode,"output was not observed exactly once",rc);
    if(g_select_calls!=3)return red(mode,"providers after the observed output were still fetched",rc);
    if(g_restore_calls!=1)return red(mode,"restore was not attempted after observed output",rc);
    if(!text_matches(&g_ad->preedit,"ab"))return red(mode,"preedit changed on observed output",rc);
    if(g_send_calls)return red(mode,"observed output was relayed",rc);
    if(!worker_dictionary_query_output_seen())
        return red(mode,"output_seen flag was lost when the outer scope closed",rc);
    if(g_ad->electronic_selected!=3||!text_same(&g_ad->electronic_body,&g_body[3]))
        return red(mode,"original provider was not restored after observed output",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_invalid_body(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    free(g_body[1].data);
    g_body[1].data=calloc(2,sizeof(UTFCHAR));
    if(!g_body[1].data)abort();
    g_body[1].data[0]=0xd800; /* lone surrogate: malformed published body */
    g_body[1].length=1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_SELECT_FAILED)return red(mode,"malformed published body was not rejected",rc);
    if(g_select_calls!=3)return red(mode,"malformed body did not stop collection at its provider",rc);
    if(g_ad->electronic_selected!=3||!text_same(&g_ad->electronic_body,&g_body[3]))
        return red(mode,"original provider was not restored after malformed body",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_owned_result(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"transaction did not succeed",rc);
    if(expect_post(mode,&r,rc))return 1;
    /* mutate the adapter hard: everything in the result must be owned */
    int rot[4]={3,1,0,2};
    rotate_slots(rot);
    g_ad->electronic_selected=0;
    g_ad->electronic_body=g_body[1];
    for(int i=0;i<4;i++)free(g_body[i].data);
    for(int i=0;i<4;i++)g_body[i]=(atok_text){0};
    const char *ids[4]={"span-only:0","span-only:1","span-only:2","span-only:3"};
    const char *names[4]={"D2","D0","D1","D3"};
    const char *bodies[4]={"B2","B0","B1","B3"};
    if(check_order_expectations(mode,&r,ids,names,bodies,4))return 1;
    if(!text_matches(&r.title,"a"))return red(mode,"title is not the owned reverse-span echo",rc);
    unsigned char payload[65536];
    size_t out=0;
    if(worker_dictionary_correction_render(&r,payload,sizeof payload,&out)==0)
        return red(mode,"display-only result rendered through schema1",rc);
    worker_dictionary_correction_result_free(&r);
    if(r.entry_count||r.title.data||r.entries[0].name.data||r.entries[0].body.data)
        return red(mode,"result_free did not zero the result",rc);
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_schema2_wire(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(0); /* selected path is response entry 1, not raw slot 0 */
    arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"transaction did not succeed",rc);
    unsigned char payload[65536]={0};
    size_t out=0;
    if(worker_dictionary_correction_render_schema2(&r,payload,sizeof payload,&out)!=0)
        return red(mode,"schema2 display-only result was not rendered",rc);
    size_t at=0;
    #define GET32(v) do{if(at+4>out)return red(mode,"truncated schema2 wire",rc);(v)=((uint32_t)payload[at]<<24)|((uint32_t)payload[at+1]<<16)|((uint32_t)payload[at+2]<<8)|payload[at+3];at+=4;}while(0)
    #define TEXT_IS(want) do{uint32_t units;GET32(units);if(units!=strlen(want)||at+2u*units>out)return red(mode,"wrong schema2 text length",rc);for(uint32_t z=0;z<units;z++){if(payload[at]||payload[at+1]!=(unsigned char)(want)[z]){fprintf(stderr,"expected %s got U+%04x at unit %u\n",(want),((unsigned)payload[at]<<8)|payload[at+1],z);return red(mode,"wrong schema2 text",rc);}at+=2;}}while(0)
    uint32_t v;
    GET32(v);if(v!=2)return red(mode,"wrong schema2 marker",rc);
    TEXT_IS("a");
    GET32(v);if(v!=1)return red(mode,"selected_index was not bound to captured provider",rc);
    GET32(v);if(v!=4)return red(mode,"wrong entry_count",rc);
    for(uint32_t i=0;i<4;i++) {
        char id[32],name[8],body[8];
        snprintf(id,sizeof id,"span-only:%u",i);
        snprintf(name,sizeof name,"D%u",i==0?2:i==1?0:i==2?1:3);
        snprintf(body,sizeof body,"B%u",i==0?2:i==1?0:i==2?1:3);
        TEXT_IS(id);TEXT_IS(name);TEXT_IS(body);
        GET32(v);if(v!=0)return red(mode,"resource_state was not NOT_FETCHED",rc);
        GET32(v);if(v!=0)return red(mode,"resource_count was nonzero",rc);
        GET32(v);if(v!=0)return red(mode,"omitted_count was nonzero",rc);
    }
    #undef GET32
    #undef TEXT_IS
    if(at!=out)return red(mode,"schema2 wire had trailing bytes",rc);
    for(int i=0;i<4;i++) {
        size_t pn=strlen(prov_path[i]);
        for(size_t pos=0;pos+2*pn<=out;pos++) {
            size_t j=0;
            for(;j<pn;j++)if(payload[pos+2*j]||payload[pos+2*j+1]!=(unsigned char)prov_path[i][j])break;
            if(j==pn)return red(mode,"owned path leaked into schema2 wire",rc);
        }
    }
    worker_dictionary_correction_result_free(&r);
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_schema2_reject(const char *mode)
{
    int slots[2]={0,1},raw[2]={1,1};
    apply_metadata(2,slots,raw,NULL);select_provider(0);arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"transaction did not succeed",rc);
    unsigned char payload[65536];
    size_t control_out=0;
    if(worker_dictionary_correction_render_schema2(&r,payload,sizeof payload,&control_out)!=0 ||
       control_out==0)
        return red(mode,"valid schema2 control result did not render",rc);
    memset(payload,0xa5,sizeof payload);
    size_t out=777;
    if(!strcmp(mode,"schema2-bad-id"))memcpy(r.entries[0].public_id,"electronic:0",13);
    else if(!strcmp(mode,"schema2-duplicate-id"))strcpy(r.entries[1].public_id,r.entries[0].public_id);
    else if(!strcmp(mode,"schema2-empty-name")){free(r.entries[0].name.data);r.entries[0].name=(atok_text){0};}
    else if(!strcmp(mode,"schema2-empty-body")){free(r.entries[0].body.data);r.entries[0].body=(atok_text){0};}
    else if(!strcmp(mode,"schema2-invalid-utf16")){r.entries[0].body.data[0]=0xd800;r.entries[0].body.length=1;}
    else if(!strcmp(mode,"schema2-resource-state"))r.entries[0].resource_count=1;
    else if(!strcmp(mode,"schema2-path")){free(r.entries[0].owned_path.data);r.entries[0].owned_path=(atok_text){0};}
    else if(!strcmp(mode,"schema2-duplicate-path")) {
        clear_capture_text(&r.entries[1].owned_path);
        if(op_copy_text(&r.entries[0].owned_path,&r.entries[1].owned_path)<0)abort();
    }
    else if(!strcmp(mode,"schema2-empty-title")){free(r.title.data);r.title=(atok_text){0};}
    else if(!strcmp(mode,"schema2-title-limit"))r.title.length=32769;
    else if(!strcmp(mode,"schema2-entry-limit"))r.entry_count=HOST_CORRECTION_MAX_DICTS+1;
    else if(!strcmp(mode,"schema2-selected-index"))r.selected_index=r.entry_count;
    int result;
    if(!strcmp(mode,"schema2-capacity"))
        result=worker_dictionary_correction_render_schema2(&r,payload,8,&out);
    else result=worker_dictionary_correction_render_schema2(&r,payload,sizeof payload,&out);
    if(result==0)return red(mode,"invalid result was rendered",rc);
    for(size_t i=0;i<sizeof payload;i++)
        if(payload[i]!=0xa5)return red(mode,"rejection changed output buffer",rc);
    if(out!=777)return red(mode,"rejection changed output length",rc);
    worker_dictionary_correction_result_free(&r);
    printf("GREEN %s\n",mode);return 0;
}

static int mode_render_schema1(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);
    select_provider(3);
    arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"transaction did not succeed",rc);
    unsigned char payload[65536];
    size_t out=0;
    if(worker_dictionary_correction_render(&r,payload,sizeof payload,&out)==0)
        return red(mode,"display-only result rendered through schema1",rc);
    if(expect_post(mode,&r,rc))return 1;
    worker_dictionary_correction_result_free(&r);
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_single_cached(const char *mode)
{
    int slots[1]={3},raw[1]={1};
    int zero_name[1]={0};
    apply_metadata(1,slots,raw,zero_name);
    select_provider(3);
    arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"single-provider transaction did not succeed",rc);
    const char *ids[1]={"span-only:0"};
    const char *names[1]={"TT"};
    const char *bodies[1]={"B3"};
    if(check_order_expectations(mode,&r,ids,names,bodies,1))return 1;
    if(g_select_calls||g_restore_calls)return red(mode,"cache-only single provider touched LE",rc);
    if(expect_post(mode,&r,rc))return 1;
    worker_dictionary_correction_result_free(&r);
    printf("GREEN %s\n",mode);
    return 0;
}

static int mode_unset_rotate(const char *mode)
{
    int slots[6]={0,1,2,3,4,5},raw[6]={1,1,1,1,1,1};
    apply_metadata(6,slots,raw,NULL);select_provider(3);arm_and_capture(mode);
    worker_q26_tx_result first={0},second={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&first);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"initial transaction failed",rc);
    const char *ids[]={"span-only:0","span-only:1","span-only:2","span-only:3","span-only:4","span-only:5"};
    const char *names[]={"D2","D0","D1","D3","XX","YY"};
    const char *bodies[]={"B2","B0","B1","B3","BX","BY"};
    if(check_order_expectations(mode,&first,ids,names,bodies,6))return 1;
    host_correction_abort(&g_s,&g_cap);
    int rot[6]={0,1,2,3,5,4};
    rotate_slots(rot);g_ad->electronic_selected=3;g_ad->electronic_body=g_body[3];
    arm_and_capture(mode);
    rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&second);
    if(rc!=WORKER_Q26_TX_OK)return red(mode,"rotated transaction failed",rc);
    if(check_order_expectations(mode,&second,ids,names,bodies,6))return 1;
    if(expect_post(mode,&second,rc))return 1;
    worker_dictionary_correction_result_free(&first);
    worker_dictionary_correction_result_free(&second);
    printf("GREEN %s\n",mode);return 0;
}

static int mode_missing_ops(const char *mode,int missing_profile)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);select_provider(3);arm_and_capture(mode);
    worker_dictionary_ops partial=g_ops;
    if(missing_profile)partial.read_profile=NULL;else partial.utf8_from_units=NULL;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&partial,&r);
    if(rc!=WORKER_Q26_TX_INTERNAL)return red(mode,"missing required ops not INTERNAL",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);return 0;
}

static int mode_profile_failure(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);select_provider(3);arm_and_capture(mode);
    g_profile_fail=1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    const char *ids[]={"span-only:0","span-only:1","span-only:2","span-only:3"};
    const char *names[]={"D0","D1","D2","D3"};
    const char *bodies[]={"B0","B1","B2","B3"};
    if(rc!=WORKER_Q26_TX_OK||check_order_expectations(mode,&r,ids,names,bodies,4))
        return red(mode,"profile read failure did not use full path sort",rc);
    if(expect_post(mode,&r,rc))return 1;
    worker_dictionary_correction_result_free(&r);
    printf("GREEN %s\n",mode);return 0;
}

static int mode_rejected_capability(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);select_provider(3);arm_and_capture(mode);
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,2,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_STALE||g_select_calls||g_restore_calls)
        return red(mode,"unknown request capability bits were not rejected before LE access",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);return 0;
}

static int mode_detail_only(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);select_provider(3);arm_and_capture(mode);
    g_detail_only_verify=1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_DETAIL_ONLY)
        return red(mode,"detail-only restore verification was not classified",rc);
    if(g_ad->electronic_selected!=3||!text_same(&g_ad->electronic_body,&g_body[3])||
       !text_matches(&g_ad->preedit,"ab"))
        return red(mode,"detail-only refusal failed to preserve restored input",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);return 0;
}

static int mode_restore_priority(const char *mode)
{
    int slots[6]={0,1,2,3,4,5},raw[6]={1,1,1,1,0,0};
    apply_metadata(6,slots,raw,NULL);select_provider(3);
    if(seed_identity_6()!=0)return red(mode,"identity seeding failed",0);
    arm_and_capture(mode);g_fail_select_provider=1;g_fail_restore=1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_UNPROVEN)return red(mode,"failed restore with a different provider was not classified UNPROVEN",rc);
    if(g_restore_calls!=1||g_ad->electronic_selected==3)
        return red(mode,"restore failure did not leave input safety unknown",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);return 0;
}

static int mode_heading_drift(const char *mode)
{
    int slots[4]={0,1,2,3},raw[4]={1,1,1,1};
    apply_metadata(4,slots,raw,NULL);select_provider(3);arm_and_capture(mode);
    g_heading_drift=1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_SELECT_FAILED)return red(mode,"post-select heading drift classification",rc);
    if(g_select_calls!=1)return red(mode,"heading drift did not happen after select",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);return 0;
}

static int mode_output_restore_fail(const char *mode)
{
    int slots[6]={0,1,2,3,4,5},raw[6]={1,1,1,1,0,0};
    apply_metadata(6,slots,raw,NULL);select_provider(3);
    if(seed_identity_6()!=0)return red(mode,"identity seeding failed",0);
    arm_and_capture(mode);g_commit_for=0;g_fail_restore=1;
    worker_q26_tx_result r={0};
    int rc=worker_dictionary_correction_transaction(&g_s,&g_cap,0,&g_ops,&r);
    if(rc!=WORKER_Q26_TX_UNPROVEN)return red(mode,"sticky output masked failed input restoration",rc);
    if(!worker_dictionary_query_output_seen()||g_send_calls)
        return red(mode,"output was not sticky and suppressed",rc);
    if(g_ad->electronic_selected==3)return red(mode,"fixture did not exercise failed restore",rc);
    if(expect_post(mode,&r,rc))return 1;
    printf("GREEN %s\n",mode);return 0;
}

static void init_providers(void)
{
    for(int i=0;i<MAXP;i++) {
        own_text(&g_path[i],prov_path[i]);
        own_text(&g_name[i],prov_name[i]);
        own_text(&g_body[i],prov_body[i]);
    }
    g_ops=(worker_dictionary_ops){0};
    g_ops.valid_text=op_valid_text;g_ops.text_equal=op_text_equal;g_ops.copy_text=op_copy_text;
    g_ops.read_title=op_read_title;g_ops.detail_state_hash=op_detail_hash;
    g_ops.diag_enabled=op_diag;g_ops.request_id=op_request_id;
    g_ops.send_audio_chunks=op_send_audio;g_ops.read_profile=op_read_profile;
    g_ops.utf8_from_units=op_utf8;
    g_ops.send_message=op_send_message;
}

int main(int argc,char **argv)
{
    const char *mode=argc>1?argv[1]:"order";
    init_providers();
    reset_globals();
    if(!strcmp(mode,"order"))return mode_order(mode);
    if(!strcmp(mode,"empty-prefix"))return mode_empty_prefix(mode);
    if(!strcmp(mode,"empty-prefix-becomes-nonempty"))return mode_empty_prefix_drift(mode,0);
    if(!strcmp(mode,"empty-prefix-input-change"))return mode_empty_prefix_drift(mode,1);
    if(!strcmp(mode,"rotate"))return mode_rotate(mode);
    if(!strcmp(mode,"identity-gap"))return mode_identity_gap(mode);
    if(!strcmp(mode,"identity-partial"))return mode_identity_partial(mode);
    if(!strcmp(mode,"dup-path"))return mode_dup_path(mode);
    if(!strcmp(mode,"select-fail"))return mode_select_fail(mode);
    if(!strcmp(mode,"restore-fail"))return mode_restore_fail(mode);
    if(!strcmp(mode,"input-drift"))return mode_input_drift(mode);
    if(!strcmp(mode,"body-alias"))return mode_body_alias(mode);
    if(!strcmp(mode,"output-seen"))return mode_output_seen(mode);
    if(!strcmp(mode,"invalid-body"))return mode_invalid_body(mode);
    if(!strcmp(mode,"owned-result"))return mode_owned_result(mode);
    if(!strcmp(mode,"schema2-wire"))return mode_schema2_wire(mode);
    if(!strncmp(mode,"schema2-",7)&&strcmp(mode,"schema2-wire"))return mode_schema2_reject(mode);
    if(!strcmp(mode,"render-schema1"))return mode_render_schema1(mode);
    if(!strcmp(mode,"single-cached"))return mode_single_cached(mode);
    if(!strcmp(mode,"unset-rotate"))return mode_unset_rotate(mode);
    if(!strcmp(mode,"missing-profile"))return mode_missing_ops(mode,1);
    if(!strcmp(mode,"missing-utf8"))return mode_missing_ops(mode,0);
    if(!strcmp(mode,"restore-priority"))return mode_restore_priority(mode);
    if(!strcmp(mode,"heading-drift"))return mode_heading_drift(mode);
    if(!strcmp(mode,"output-restore-fail"))return mode_output_restore_fail(mode);
    if(!strcmp(mode,"detail-only"))return mode_detail_only(mode);
    if(!strcmp(mode,"request-flags"))return mode_rejected_capability(mode);
    if(!strcmp(mode,"profile-read-fail"))return mode_profile_failure(mode);
    fprintf(stderr,"unknown mode %s\n",mode);
    return 2;
}
