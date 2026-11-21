/* RED: ordered restore after a non-root link search (repository-external copy).
 *
 * P1 prepare (only when the root is filtered) -> SELECT(root owned path) ->
 * verify -> P2 prepare -> strict identity verification.  Any output stops all
 * further LE operations.  A failure never sends SELECT after P1 failure and
 * never sends P2 after SELECT failure.
 *
 * Sequence allocation is fixed: P1=seq, SELECT=seq+1, P2=seq+2.  Operations
 * that are skipped (root already hit / already selected) leave a gap; the
 * high-water mark still advances past every value that was reserved.
 */
#define _GNU_SOURCE
#include "le_host.c"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

iml_methods_t _iml_methods;
iml_methods_wrapper_t _iml_methods_wrapper;
void *host_file_function(const char *name) { (void)name; return NULL; }
int host_readonly_begin(uint32_t command) { (void)command; return 0; }
int host_readonly_end(void) { return 0; }

enum {
    M_OK = 0, M_P1_OUTPUT, M_P1_RAWFAIL,
    M_SEL_OUTPUT, M_SEL_NOOP, M_SEL_INPUT, M_SEL_BADACT, M_SEL_RAWLOST,
    M_P2_OUTPUT, M_P2_BODY, M_P2_PREFIX, M_P2_RAWLOST,
    M_PROVIDER_EXPANDED, M_P1_BADACT, M_P2_BADACT, M_NORMALIZED,
    M_PROVIDER_TRANSIENT
};

static host_session *S;
static if_methods_t fake_methods;
static unsigned sends, deletes, output_calls, select_calls, prepare_calls;
static unsigned bad_frame, bad_stage;
static uint32_t seq0;
static int mode, root_slot, output_seen_arg;
static atok_text paths[3], bodies[3], original_prefix;
static void *owned[32];
static size_t owned_count;

static UTFCHAR *u16(const char *s)
{
    size_t n=strlen(s);
    UTFCHAR *p=calloc(n+1,sizeof(*p));
    assert(p&&owned_count<sizeof owned/sizeof owned[0]);
    owned[owned_count++]=p;
    for(size_t i=0;i<n;i++)p[i]=(unsigned char)s[i];
    return p;
}
static atok_text text(const char *s) { return (atok_text){u16(s),strlen(s)}; }
static int same_text(const atok_text *a,const atok_text *b)
{ return correction_same(a,b); }
static void observe_output(void *user,atok_output_kind kind,const void *data)
{ (void)user;(void)kind;(void)data;++output_calls; }
static void action(void)
{
    int iv[4]={4,0,(int)0x8c100001u,0};
    IMAuxDrawCallbackStruct d={"jp.co.justsystem.atokx3.BasicAux",1,4,iv,0,NULL};
    assert(atok_adapter_instruction(&S->ui,IMM_AUX_DRAW_2,&d)==1);
}
static void bad_action(void)
{
    int iv[4]={4,0,(int)0x8c100005u,0};
    IMAuxDrawCallbackStruct d={"jp.co.justsystem.atokx3.BasicAux",1,4,iv,0,NULL};
    assert(atok_adapter_instruction(&S->ui,IMM_AUX_DRAW_2,&d)==1);
}
/* Simulate the LE re-ordering caused by SELECT: the root path moves to slot 2
 * and becomes the selected entry. */
static void select_root(void)
{
    atok_adapter *a=&S->ui;
    int old=root_slot;
    a->electronic_paths[old]=paths[1];
    a->electronic_paths[1]=paths[2];
    a->electronic_paths[2]=paths[0];
    a->electronic_raw_enabled[old]=1;
    a->electronic_raw_enabled[1]=1;
    a->electronic_raw_enabled[2]=1;
    a->electronic_selected=2;
    a->electronic_body=bodies[0];
    a->electronic_lookup_prefix=(atok_text){0};
    ++a->electronic_metadata_revision;
    ++a->electronic_body_revision;
    root_slot=2;
}
static void fake_event(iml_session le,IMInputEvent *e)
{
    assert(le==&S->le&&e);
    assert(e->type==IM_EventAuxSet);
    ++sends;
    IMAuxDrawCallbackStruct *a=e->aux.aux;
    assert(a&&a->aux_index==1&&a->aux_name&&
           !strcmp(a->aux_name,"jp.co.justsystem.atokx3.BasicAux"));
    const int *v=a->integer_values;
    if(a->count_integer_values==5&&(uint32_t)v[2]==0x8c000002u) {
        ++select_calls;
        int index=-1;
        for(int i=0;i<S->ui.electronic_count;i++)
            if(same_text(&S->ui.electronic_paths[i],&paths[0]))index=i;
        if(v[0]!=5||v[1]!=1||(uint32_t)v[3]!=seq0+1u||
           v[4]!=index||a->count_string_values!=1||!a->string_values||
           a->string_values[0].encoding!=UTF16_CODESET||
           a->string_values[0].char_length!=paths[0].length||
           memcmp(a->string_values[0].text.utf_chars,paths[0].data,
                  paths[0].length*sizeof(UTFCHAR)))++bad_frame;
        switch(mode) {
        case M_SEL_OUTPUT: host_output_observed(S,ATOK_COMMIT,NULL); break;
        case M_SEL_INPUT:
            S->ui.preedit.data[0]='z';
            ++S->ui.electronic_metadata_revision; action(); break;
        case M_SEL_BADACT: bad_action(); break;
        case M_SEL_RAWLOST:
            select_root(); S->ui.electronic_raw_enabled[root_slot]=0; break;
        case M_SEL_NOOP: ++S->ui.electronic_metadata_revision; action(); break;
        default: select_root(); action(); break;
        }
        if(mode==M_PROVIDER_TRANSIENT)
            S->ui.electronic_raw_enabled[1]=0;
        return;
    }
    if(a->count_integer_values==6&&(uint32_t)v[2]==0x81001001u) {
        ++prepare_calls;
        int p2=S->ui.electronic_selected==root_slot;
        if(v[0]!=6||v[1]!=0||v[4]!=17||v[5]!=0||a->count_string_values!=0)
            ++bad_frame;
        else if(!p2&&(uint32_t)v[3]!=seq0)++bad_frame;
        else if(p2&&(uint32_t)v[3]!=seq0+2u)++bad_frame;
        if(!p2) {
            if(mode==M_P1_OUTPUT) {
                host_output_observed(S,ATOK_FORWARD_KEY,NULL); return;
            }
            S->ui.electronic_raw_enabled[root_slot]=
                mode==M_P1_RAWFAIL?0:1;
            if(mode==M_PROVIDER_TRANSIENT) {
                S->ui.electronic_count=3;
                S->ui.electronic_raw_enabled[3]=0;
            }
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision;
            if(mode==M_P1_BADACT) bad_action(); else action();
            return;
        }
        switch(mode) {
        case M_NORMALIZED:
            S->ui.electronic_heading=text("a");
            S->ui.electronic_body=bodies[0];
            S->ui.electronic_lookup_prefix=text("a");
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision; action(); break;
        case M_P2_BADACT:
            S->ui.electronic_heading=text("a");
            S->ui.electronic_body=bodies[0];
            S->ui.electronic_lookup_prefix=original_prefix;
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision; bad_action(); break;
        case M_P2_OUTPUT: host_output_observed(S,ATOK_COMMIT,NULL); break;
        case M_P2_BODY:
            S->ui.electronic_heading=text("a");
            S->ui.electronic_body=text("wrong");
            S->ui.electronic_lookup_prefix=original_prefix;
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision; action(); break;
        case M_P2_PREFIX:
            S->ui.electronic_heading=text("a");
            S->ui.electronic_body=bodies[0];
            S->ui.electronic_lookup_prefix=text("x");
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision; action(); break;
        case M_P2_RAWLOST:
            S->ui.electronic_heading=text("a");
            S->ui.electronic_body=bodies[0];
            S->ui.electronic_lookup_prefix=original_prefix;
            S->ui.electronic_raw_enabled[root_slot]=0;
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision; action(); break;
        default:
            S->ui.electronic_heading=text("a");
            S->ui.electronic_body=bodies[0];
            S->ui.electronic_lookup_prefix=original_prefix;
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision; action(); break;
        }
        return;
    }
    ++bad_stage;
}
static void *fake_delete(iml_session le){assert(le==&S->le);++deletes;return NULL;}
static void *fake_delete2(iml_session le)
{
    IMText *caches[2]={le->status_cache.text,le->PreEditTextInfo.text};
    int sizes[2]={DEFAULTStatusCacheSize, DEFAULTPreEditTextBufferSize};
    for(int k=0;k<2;k++)if(caches[k]) {
        for(int i=0;i<sizes[k];i++)free(caches[k]->feedback[i].feedbacks);
        free(caches[k]->feedback);free(caches[k]->text.utf_chars);free(caches[k]);
    }
    return NULL;
}
static Bool fake_create(iml_session le,IMArgList args,int count)
{(void)le;(void)args;(void)count;return True;}
static Bool fake_destroy(iml_session le){(void)le;return True;}
static void fake_unset_focus(iml_session le){assert(le==&S->le);}
static void setup(void)
{
    memset(sessions,0,sizeof sessions);S=&sessions[0];S->id=7;
    atok_adapter_init(&S->ui,host_output_observed,S);
    owned_count=0;
    paths[0]=text("/D0");paths[1]=text("/D1");paths[2]=text("/D2");
    bodies[0]=text("root <a href=\"word\">link</a>");
    bodies[1]=text("target body");bodies[2]=text("third body");
    original_prefix=text("a");
    atok_adapter *a=&S->ui;
    a->focused=1;a->caret=1;a->preedit=text("ab");
    a->preedit_feedback=calloc(2,sizeof(uint32_t));
    assert(a->preedit_feedback);owned[owned_count++]=a->preedit_feedback;
    a->preedit_feedback[0]=1;a->preedit_feedback[1]=2;
    a->electronic_count=3;a->electronic_selected=0;
    for(int i=0;i<3;i++){a->electronic_paths[i]=paths[i];a->electronic_raw_enabled[i]=1;}
    a->electronic_heading=text("a");a->electronic_body=bodies[0];
    a->electronic_lookup_prefix=original_prefix;
    a->electronic_metadata_revision=1;a->electronic_body_revision=1;
    a->electronic_key_generation=3;a->electronic_key_selected=0;
    a->electronic_key_granted=1;a->electronic_key_granted_generation=3;
    a->electronic_key_metadata_revision=1;a->electronic_key_body_revision=1;
    fake_methods=(if_methods_t){0};fake_methods.if_SendEvent=fake_event;
    fake_methods.if_UnsetSCFocus=fake_unset_focus;
    fake_methods.if_CreateSC=fake_create;fake_methods.if_DestroySC=fake_destroy;
    methods=&fake_methods;
    callbacks.iml_delete=fake_delete;
    callbacks.iml_delete2=fake_delete2;
    output=observe_output;
    sends=deletes=output_calls=select_calls=prepare_calls=bad_frame=bad_stage=0;
    mode=M_OK;root_slot=0;seq0=100;output_seen_arg=0;
}
static void done(host_correction_capture *c)
{
    host_correction_clear(c);
    atok_adapter *a=&S->ui;
    a->preedit=(atok_text){0};a->preedit_feedback=NULL;
    for(int i=0;i<10;i++)a->electronic_paths[i]=(atok_text){0};
    for(int i=0;i<9;i++){a->candidates[i]=(atok_text){0};a->comments[i]=(atok_text){0};}
    a->electronic_heading=(atok_text){0};a->electronic_body=(atok_text){0};
    a->electronic_lookup_prefix=(atok_text){0};
    atok_adapter_destroy(a);
    for(size_t i=0;i<owned_count;i++)free(owned[i]);
    owned_count=0;
}
static int capture(host_correction_capture *c)
{ return host_correction_capture_begin(S,c)==0&&c->active; }
static void after_nonroot_search(void)
{
    atok_adapter *a=&S->ui;
    a->electronic_selected=1;
    a->electronic_raw_enabled[0]=0;
    a->electronic_raw_enabled[1]=1;
    a->electronic_raw_enabled[2]=0;
    a->electronic_heading=text("word");
    a->electronic_body=bodies[1];
    a->electronic_lookup_prefix=(atok_text){0};
    ++a->electronic_metadata_revision;
    ++a->electronic_body_revision;
}
static int run_case(const char *name,int m,int expected,
                    int (*pre)(host_correction_capture *,uint32_t *),
                    int want_sends,int want_selects,int want_prepares)
{
    host_correction_capture c={0};
    setup();
    if(m==M_PROVIDER_EXPANDED||m==M_PROVIDER_TRANSIENT)
        S->ui.electronic_raw_enabled[2]=0;
    if(m==M_NORMALIZED) {
        S->ui.electronic_heading=text("a");
        S->ui.electronic_lookup_prefix=(atok_text){0};
    }
    if(!capture(&c)){printf("%s: capture failed\n",name);done(&c);return 1;}
    if(pre==NULL)after_nonroot_search();
    mode=m;uint32_t seq=seq0;
    host_session *base=S;
    if(pre)pre(&c,&seq);
    int rc=host_span_link_restore_root_ordered(S,&c,seq,output_seen_arg);
    S=base;
    int ok=rc==expected&&(int)sends==want_sends&&
        (int)select_calls==want_selects&&(int)prepare_calls==want_prepares&&
        bad_frame==0&&bad_stage==0;
    if(expected==HOST_SPAN_LINK_EXACT||expected==HOST_SPAN_LINK_NORMALIZED) {
        int slot=-1;
        for(int i=0;i<S->ui.electronic_count;i++)
            if(same_text(&S->ui.electronic_paths[i],&paths[0]))slot=i;
        ok=ok&&slot>=0&&S->ui.electronic_selected==slot&&
            S->ui.electronic_raw_enabled[slot]&&
            same_text(&S->ui.electronic_body,&bodies[0]);
    }
    if(want_sends>0&&(expected==HOST_SPAN_LINK_ERROR||
                       expected==HOST_SPAN_LINK_RESTORE_FAILED))
        ok=ok&&!c.active;
    if(want_sends>0&&expected==HOST_SPAN_LINK_OUTPUT_SEEN)
        ok=ok&&!c.active;
    if(!ok)printf("%s: rc=%d want=%d sends=%u sel=%u prep=%u bad=%u stage=%u\n",
                  name,rc,expected,sends,select_calls,prepare_calls,bad_frame,bad_stage);
    done(&c);
    return ok?0:1;
}
static int pre_output(host_correction_capture *c,uint32_t *seq)
{ (void)c;(void)seq;output_seen_arg=1;return 0; }
static int pre_input(host_correction_capture *c,uint32_t *seq)
{ (void)c;(void)seq;S->ui.preedit.data[0]='z';return 0; }
static int pre_path_missing(host_correction_capture *c,uint32_t *seq)
{ (void)c;(void)seq;S->ui.electronic_paths[0]=text("/DX");return 0; }
static int pre_path_dup(host_correction_capture *c,uint32_t *seq)
{ (void)c;(void)seq;S->ui.electronic_paths[2]=paths[0];return 0; }
static int pre_seq_stale(host_correction_capture *c,uint32_t *seq)
{ (void)seq;c->span_link_sequence_high_water=seq0;c->span_link_sequence_valid=1;return 0; }
static int pre_seq_boundary(host_correction_capture *c,uint32_t *seq)
{ (void)c;*seq=(uint32_t)INT_MAX-1;return 0; }
static int pre_other_session(host_correction_capture *c,uint32_t *seq)
{
    (void)c;(void)seq;
    /* A different live session must be rejected even if metadata is copied. */
    S=&sessions[1];S->id=8;S->ui=sessions[0].ui;
    return 0;
}
static int pre_root_hit(host_correction_capture *c,uint32_t *seq)
{
    (void)c;(void)seq;
    /* Root is already a hit but another provider is selected: skip P1. */
    S->ui.electronic_selected=1;
    return 0;
}
static int pre_root_selected(host_correction_capture *c,uint32_t *seq)
{
    (void)c;(void)seq;
    /* Root is already hit and selected: P2 only. */
    S->ui.electronic_selected=0;
    return 0;
}
static int pre_unallowed_selected(host_correction_capture *c,uint32_t *seq)
{
    (void)c;(void)seq;
    S->ui.electronic_paths[1]=text("/DX");
    S->ui.electronic_selected=1;
    return 0;
}
static int pre_display_drift(host_correction_capture *c,uint32_t *seq)
{
    (void)c;(void)seq;
    after_nonroot_search();
    S->ui.page_start++;
    return 0;
}
static int pre_forged_feedback(host_correction_capture *c,uint32_t *seq)
{
    (void)seq;
    c->feedback[1]=1;
    S->ui.preedit_feedback[1]=1;
    return 0;
}
static int pre_extra_provider(host_correction_capture *c,uint32_t *seq)
{
    (void)c;(void)seq;
    S->ui.electronic_paths[3]=text("/D3");
    S->ui.electronic_raw_enabled[3]=1;
    S->ui.electronic_count=4;
    return 0;
}
static int pre_transient_provider(host_correction_capture *c,uint32_t *seq)
{
    after_nonroot_search();
    pre_extra_provider(c,seq);
    return 0;
}
static int pre_root_filtered_selected(host_correction_capture *c,uint32_t *seq)
{
    (void)c;(void)seq;
    S->ui.electronic_raw_enabled[0]=0;
    return 0;
}
int main(void)
{
    int fail=0;
    fail|=run_case("precheck-output-seen",M_OK,HOST_SPAN_LINK_OUTPUT_SEEN,
                   pre_output,0,0,0);
    fail|=run_case("precheck-input-drift",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_input,0,0,0);
    fail|=run_case("precheck-path-missing",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_path_missing,0,0,0);
    fail|=run_case("precheck-path-duplicate",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_path_dup,0,0,0);
    fail|=run_case("precheck-seq-stale",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_seq_stale,0,0,0);
    fail|=run_case("precheck-seq-boundary",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_seq_boundary,0,0,0);
    fail|=run_case("precheck-other-session",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_other_session,0,0,0);
    fail|=run_case("unallowed-selected",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_unallowed_selected,0,0,0);
    fail|=run_case("display-drift",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_display_drift,0,0,0);
    fail|=run_case("forged-feedback",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_forged_feedback,0,0,0);
    fail|=run_case("extra-provider",M_OK,HOST_SPAN_LINK_RESTORE_FAILED,
                    pre_extra_provider,1,0,1);
    fail|=run_case("root-filtered-selected",M_OK,HOST_SPAN_LINK_ERROR,
                   pre_root_filtered_selected,0,0,0);
    fail|=run_case("p1-bad-action",M_P1_BADACT,HOST_SPAN_LINK_ERROR,
                   NULL,1,0,1);
    fail|=run_case("p2-bad-action",M_P2_BADACT,HOST_SPAN_LINK_ERROR,
                   NULL,3,1,2);
    fail|=run_case("p1-output",M_P1_OUTPUT,HOST_SPAN_LINK_OUTPUT_SEEN,
                   NULL,1,0,1);
    fail|=run_case("p1-raw-fail",M_P1_RAWFAIL,HOST_SPAN_LINK_RESTORE_FAILED,
                   NULL,1,0,1);
    fail|=run_case("select-output",M_SEL_OUTPUT,HOST_SPAN_LINK_OUTPUT_SEEN,
                   NULL,2,1,1);
    fail|=run_case("select-noop",M_SEL_NOOP,HOST_SPAN_LINK_RESTORE_FAILED,
                   NULL,2,1,1);
    fail|=run_case("select-input-drift",M_SEL_INPUT,HOST_SPAN_LINK_ERROR,
                   NULL,2,1,1);
    fail|=run_case("select-bad-action",M_SEL_BADACT,HOST_SPAN_LINK_ERROR,
                   NULL,2,1,1);
    fail|=run_case("select-raw-lost",M_SEL_RAWLOST,HOST_SPAN_LINK_RESTORE_FAILED,
                   NULL,2,1,1);
    fail|=run_case("p2-output",M_P2_OUTPUT,HOST_SPAN_LINK_OUTPUT_SEEN,
                   NULL,3,1,2);
    fail|=run_case("p2-body",M_P2_BODY,HOST_SPAN_LINK_RESTORE_FAILED,
                   NULL,3,1,2);
    fail|=run_case("p2-prefix",M_P2_PREFIX,HOST_SPAN_LINK_RESTORE_FAILED,
                   NULL,3,1,2);
    fail|=run_case("p2-raw-lost",M_P2_RAWLOST,HOST_SPAN_LINK_RESTORE_FAILED,
                   NULL,3,1,2);
    fail|=run_case("success-rotated",M_OK,HOST_SPAN_LINK_EXACT,
                   NULL,3,1,2);
    fail|=run_case("provider-set-expanded",M_PROVIDER_EXPANDED,
                    HOST_SPAN_LINK_RESTORE_FAILED,NULL,3,1,2);
    fail|=run_case("provider-added-transient",M_PROVIDER_TRANSIENT,
                    HOST_SPAN_LINK_EXACT,pre_transient_provider,3,1,2);
    fail|=run_case("empty-prefix-normalized",M_NORMALIZED,
                   HOST_SPAN_LINK_NORMALIZED,NULL,3,1,2);
    fail|=run_case("skip-p1-root-hit",M_OK,HOST_SPAN_LINK_EXACT,
                   pre_root_hit,2,1,1);
    fail|=run_case("root-already-selected",M_OK,HOST_SPAN_LINK_EXACT,
                   pre_root_selected,1,0,1);
    if(fail)puts("R3 RED FAILED");
    else puts("R3 OK");
    return fail?1:0;
}
