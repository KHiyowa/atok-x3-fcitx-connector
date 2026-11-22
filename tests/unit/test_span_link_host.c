/* Host-only fake-LE contract tests for hidden span-link operations. */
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

static host_session *S;
static if_methods_t fake_methods;
static unsigned events, deletes, output_calls, search_calls, select_calls, prepare_calls;
static unsigned bad_frame, event_mode;
static int nonroot_select_fixture;
static int nonroot_display_drift;
static unsigned prep_mode;
static uint32_t expected_seq;
static int disable_raw_on_select,select_output,bad_select_action;
static int root_slot;
static atok_text paths[2], bodies[2];
static UTFCHAR invalid_body_data[]={0xd800};
static UTFCHAR alternate_expected_path[]={'/','D','2'};
static void *owned[96];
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
static int is_text(const atok_text *t,const char *s)
{
    size_t n=strlen(s);
    if(!t||t->length!=n||(n&&!t->data))return 0;
    for(size_t i=0;i<n;i++)if(t->data[i]!=(unsigned char)s[i])return 0;
    return 1;
}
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
static void fake_event(iml_session le,IMInputEvent *e)
{
    assert(le==&S->le&&e);
    if(e->type==IM_EventKeyList) {
        assert(e->keylist.n_key==1&&e->keylist.keylist);
        ++events;return;
    }
    assert(e->type==IM_EventAuxSet);
    ++events;
    IMAuxDrawCallbackStruct *a=e->aux.aux;
    assert(a&&a->aux_index==1&&a->aux_name&&
           !strcmp(a->aux_name,"jp.co.justsystem.atokx3.BasicAux"));
    const int *v=a->integer_values;
    if(a->count_integer_values==5&&(uint32_t)v[2]==0x8c000003u) {
        ++search_calls;
        if(v[0]!=5||v[1]!=1||(uint32_t)v[3]!=expected_seq+(nonroot_select_fixture?1u:0u)||v[4]!=2||
           a->count_string_values!=1||!a->string_values||
           a->string_values[0].encoding!=UTF16_CODESET||
           a->string_values[0].char_length!=4||
           memcmp(a->string_values[0].text.utf_chars,
                  (UTFCHAR[]){'w','o','r','d'},4*sizeof(UTFCHAR)))++bad_frame;
        if(nonroot_display_drift==2) S->ui.page_start++;
        if(event_mode==1||event_mode==9)S->ui.preedit.data[0]='z';
        if(event_mode==2)host_output_observed(S,ATOK_COMMIT,NULL);
        if(event_mode==3)bad_action();
        else if(event_mode==4)action();
        if(event_mode==3||event_mode==4||event_mode==5||event_mode==7||
           event_mode==8||event_mode==9||event_mode==10||event_mode==11||
           event_mode==16) {
            S->ui.electronic_heading=text(event_mode==7?"wrong":"word");
            S->ui.electronic_body=event_mode==10?
                (atok_text){invalid_body_data,1}:bodies[1];
            S->ui.electronic_lookup_prefix=event_mode==16?text("a"):(atok_text){0};
            if(event_mode!=8) {
                ++S->ui.electronic_metadata_revision;
                ++S->ui.electronic_body_revision;
            }
            if(event_mode==11) {
                S->ui.electronic_paths[0]=paths[1];
                S->ui.electronic_paths[1]=paths[0];
            }
        }
        if(event_mode==6) {
            S->ui.electronic_selected=1;
            S->ui.electronic_heading=text("word");
            S->ui.electronic_body=bodies[1];
            ++S->ui.electronic_metadata_revision;
            ++S->ui.electronic_body_revision;
        }
        return;
    }
    if(a->count_integer_values==5&&(uint32_t)v[2]==0x8c000002u) {
        ++select_calls;
        int expected_slot=nonroot_select_fixture?1:root_slot;
        if(v[0]!=5||v[1]!=1||(uint32_t)v[3]!=expected_seq||v[4]!=expected_slot||
           a->count_string_values!=1||
           !a->string_values||a->string_values[0].encoding!=UTF16_CODESET||
           a->string_values[0].char_length!=3||v[4]<0||v[4]>=S->ui.electronic_count||
           memcmp(a->string_values[0].text.utf_chars,
                   paths[expected_slot].data,3*sizeof(UTFCHAR)))++bad_frame;
        if(v[4]<0||v[4]>=S->ui.electronic_count){++bad_frame;return;}
        S->ui.electronic_selected=v[4];
        S->ui.electronic_body=bodies[v[4]];
        if(nonroot_display_drift==1) S->ui.page_start++;
        if(disable_raw_on_select)S->ui.electronic_raw_enabled[v[4]]=0;
        if(select_output)host_output_observed(S,ATOK_COMMIT,NULL);
        if(bad_select_action)bad_action();else action();
        return;
    }
    ++prepare_calls;
    if(a->count_integer_values!=6||v[0]!=6||v[1]!=0||
       (uint32_t)v[2]!=0x81001001u||(uint32_t)v[3]!=expected_seq+1u||v[4]!=17||v[5]!=0||
       a->count_string_values!=0)++bad_frame;
    /* Prepare publishes root without assuming its current provider slot. */
    for(int i=0;i<S->ui.electronic_count;i++)
        if(S->ui.electronic_paths[i].length==3&&
           !memcmp(S->ui.electronic_paths[i].data,paths[root_slot].data,3*sizeof(UTFCHAR)))
            S->ui.electronic_selected=i;
    S->ui.electronic_heading=text("a");
    S->ui.electronic_body=bodies[root_slot];
    if(prep_mode==0)S->ui.electronic_lookup_prefix=(atok_text){0};
    else if(prep_mode==1)S->ui.electronic_lookup_prefix=text("a");
    else if(prep_mode==2)S->ui.electronic_lookup_prefix=text("x");
    else if(prep_mode==3)S->ui.electronic_lookup_prefix=text("ab");
    else if(prep_mode==4)S->ui.electronic_lookup_prefix=text("a");
    else if(prep_mode==5)S->ui.electronic_body=text("wrong");
    if(prep_mode==6)S->ui.electronic_raw_enabled[0]=0;
    if(prep_mode==7)S->ui.electronic_lookup_prefix=text("x");
    if(prep_mode==8)S->ui.electronic_selected=1;
    if(prep_mode==12)S->ui.electronic_lookup_prefix=text("ab");
    if(prep_mode==15)S->ui.electronic_lookup_prefix=text("a");
    if(S->span_link_root.snapshot.capture_class==1) {
        ++S->ui.electronic_metadata_revision;
        ++S->ui.electronic_body_revision;
        S->ui.electronic_lookup_prefix=text("a");
    }
    if(prep_mode==10)host_output_observed(S,ATOK_FORWARD_KEY,NULL);
    if(prep_mode==11)bad_action();
    else if(prep_mode==13)S->ui.electronic_heading=text("wrong");
    else if(prep_mode==14)S->ui.window_action_overflow=1;
    else action();
}
static void *fake_delete(iml_session le){assert(le==&S->le);++deletes;return NULL;}
static void *fake_delete2(iml_session le)
{
    IMText *caches[2]={le->status_cache.text,le->PreEditTextInfo.text};
    int sizes[2]={DEFAULTStatusCacheSize,DEFAULTPreEditTextBufferSize};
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
    paths[0]=text("/D0");paths[1]=text("/D1");
    bodies[0]=text("root <a href=\"word\">link</a>");bodies[1]=text("target body");
    atok_adapter *a=&S->ui;
    a->focused=1;a->caret=1;a->preedit=text("ab");
    a->preedit_feedback=calloc(2,sizeof(uint32_t));
    assert(a->preedit_feedback);owned[owned_count++]=a->preedit_feedback;
    a->preedit_feedback[0]=1;a->preedit_feedback[1]=2;
    a->electronic_count=2;a->electronic_selected=0;
    for(int i=0;i<2;i++){a->electronic_paths[i]=paths[i];a->electronic_raw_enabled[i]=1;}
    a->electronic_heading=text("a");a->electronic_body=bodies[0];
    a->electronic_lookup_prefix=(atok_text){0};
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
    events=deletes=output_calls=search_calls=select_calls=prepare_calls=bad_frame=0;
    event_mode=prep_mode=0;expected_seq=0;disable_raw_on_select=0;
    select_output=bad_select_action=0;root_slot=0;
    nonroot_select_fixture=0;
    nonroot_display_drift=0;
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
static IMText word(void)
{
    static UTFCHAR w[]={'w','o','r','d'};
    IMText t={.encoding=UTF16_CODESET,.char_length=4};t.text.utf_chars=w;return t;
}
static IMText path0(void)
{
    IMText t={.encoding=UTF16_CODESET,.char_length=3};t.text.utf_chars=paths[0].data;return t;
}
static int search_contract(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    IMText w=word(),p=path0();event_mode=5;expected_seq=41;
    host_span_link_result rc=host_span_link_search(S,&c,41,&w,&p,0);
    expected_seq=42;
    host_span_link_result restore=host_span_link_restore_root(S,&c,42,0);
    int ok=rc==HOST_SPAN_LINK_EXACT&&search_calls==1&&events==2&&deletes==2&&!bad_frame&&
           restore==HOST_SPAN_LINK_EXACT&&prepare_calls==1&&S->ui.window_action_count==0&&
           is_text(&S->ui.electronic_heading,"a")&&
           is_text(&S->ui.electronic_body,"root <a href=\"word\">link</a>");
    done(&c);if(!ok)fprintf(stderr,"search/restore fixed frame failed rc=%d restore=%d calls=%u bad=%u\n",rc,restore,search_calls,bad_frame);
    return !ok;
}
static int search_rejects(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    IMText w=word(),p=path0();UTFCHAR unsafe[]={'w',':','d'};w.text.utf_chars=unsafe;w.char_length=3;
    expected_seq=42;
    int invalid=host_span_link_search(S,&c,42,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    host_session other=*S;other.id=8;
    w=word();int session=host_span_link_search(&other,&c,45,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    w=word();S->ui.electronic_paths[0]=text("/DX");
    int path=host_span_link_search(S,&c,44,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    S->ui.electronic_paths[0]=paths[0];
    w=word();w.text.utf_chars=(UTFCHAR[]){'l','o','s','t'};
    int anchor=host_span_link_search(S,&c,48,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    w=word();event_mode=0;expected_seq=49;
    int noop=host_span_link_search(S,&c,49,&w,&p,0)==HOST_SPAN_LINK_SEARCH_FAILED&&events==1;
    int replay=host_span_link_search(S,&c,49,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==1;
    expected_seq=50;
    int noop_recovered=host_span_link_restore_root(S,&c,50,0)==HOST_SPAN_LINK_EXACT&&
        prepare_calls==1;
    done(&c);
    setup();if(!capture(&c))return 1;
    w=word();p=path0();event_mode=6;expected_seq=50;
    int provider_after=host_span_link_search(S,&c,50,&w,&p,0)==HOST_SPAN_LINK_SEARCH_FAILED&&
                       S->ui.electronic_selected==1&&c.active;
    expected_seq=51;
    host_span_link_result recovered=host_span_link_restore_root(S,&c,51,0);
    int recovered_root=recovered==HOST_SPAN_LINK_EXACT&&
        is_text(&S->ui.electronic_paths[S->ui.electronic_selected],"/D0")&&
        is_text(&S->ui.electronic_body,"root <a href=\"word\">link</a>");
    done(&c);
    setup();if(!capture(&c))return 1;
    w=word();p=path0();event_mode=7;expected_seq=56;
    int wrong_heading=host_span_link_search(S,&c,56,&w,&p,0)==HOST_SPAN_LINK_SEARCH_FAILED;
    expected_seq=57;
    host_span_link_result heading_recovered=host_span_link_restore_root(S,&c,57,0);
    int heading_recovery=wrong_heading&&heading_recovered==HOST_SPAN_LINK_EXACT;
    done(&c);
    setup();if(!capture(&c))return 1;
    p=path0();w=word();UTFCHAR slash_word[]={'w','/','d'};w.text.utf_chars=slash_word;w.char_length=3;
    int slash=host_span_link_search(S,&c,52,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    w=word();UTFCHAR backslash_word[]={'w','\\','d'};w.text.utf_chars=backslash_word;w.char_length=3;
    int backslash=host_span_link_search(S,&c,52,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    w=word();UTFCHAR control_word[]={'w',0x1f,'d'};w.text.utf_chars=control_word;w.char_length=3;
    int control=host_span_link_search(S,&c,52,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    w=word();UTFCHAR invalid_utf16[]={0xd800};w.text.utf_chars=invalid_utf16;w.char_length=1;
    int bad_utf16=host_span_link_search(S,&c,52,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    w=word();w.char_length=0;
    int empty_word=host_span_link_search(S,&c,52,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    UTFCHAR *too_long=calloc(257,sizeof(*too_long));assert(too_long);
    for(int i=0;i<257;i++)too_long[i]='w';
    w.text.utf_chars=too_long;w.char_length=257;
    int long_word=host_span_link_search(S,&c,53,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    free(too_long);
    done(&c);
    setup();if(!capture(&c))return 1;
    p=path0();w=word();expected_seq=54;
    int sticky=host_span_link_search(S,&c,54,&w,&p,1)==HOST_SPAN_LINK_OUTPUT_SEEN&&events==0;
    done(&c);
    setup();if(!capture(&c))return 1;
    expected_seq=55;
    host_span_link_result overflow=host_span_link_restore_root(S,&c,UINT32_MAX,0);
    int overflow_rejected=overflow==HOST_SPAN_LINK_ERROR&&events==0;
    done(&c);
    setup();if(!capture(&c))return 1;
    w=word();p=path0();event_mode=1;expected_seq=43;
    int drift=host_span_link_search(S,&c,43,&w,&p,0)==HOST_SPAN_LINK_SEARCH_FAILED&&events==1&&deletes==1;
    done(&c);
    setup();if(!capture(&c))return 1;
    S->ui.electronic_selected=1;S->ui.electronic_body=bodies[1];
    w=word();p=path0();expected_seq=47;
    int provider=host_span_link_search(S,&c,47,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    done(&c);
    if(!invalid||!session||!path||!anchor||!drift||!noop||!replay||!noop_recovered||!provider||
       !provider_after||!recovered_root||!wrong_heading||!heading_recovery||
       !slash||!backslash||!control||!bad_utf16||!empty_word||!long_word||!sticky||!overflow_rejected)
        fprintf(stderr,"search rejects inv=%d session=%d path=%d anchor=%d drift=%d "
            "noop=%d replay=%d noop_recovery=%d provider=%d postprovider=%d recovery=%d wrong_heading=%d heading_recovery=%d slash=%d backslash=%d control=%d utf16=%d empty=%d long=%d sticky=%d overflow=%d\n",
            invalid,session,path,anchor,drift,noop,replay,noop_recovered,provider,provider_after,recovered_root,
            wrong_heading,heading_recovery,slash,backslash,control,bad_utf16,empty_word,
            long_word,sticky,overflow_rejected);
    return !(invalid&&session&&path&&anchor&&drift&&noop&&replay&&noop_recovered&&provider&&provider_after&&
             recovered_root&&wrong_heading&&heading_recovery&&slash&&backslash&&control&&
             bad_utf16&&empty_word&&long_word&&sticky&&overflow_rejected);
}
static int restore_mode(unsigned mode,int expect,int switch_provider)
{
    host_correction_capture c={0};setup();
    if(mode==12) {
        S->ui.preedit=text("abc");
        S->ui.preedit_feedback=calloc(3,sizeof(uint32_t));
        assert(S->ui.preedit_feedback);owned[owned_count++]=S->ui.preedit_feedback;
        S->ui.preedit_feedback[0]=1;S->ui.preedit_feedback[1]=1;S->ui.preedit_feedback[2]=2;
        S->ui.electronic_lookup_prefix=text("a");
    }
    if(mode==15)S->ui.electronic_lookup_prefix=text("a");
    if(!capture(&c))return 1;
    if(switch_provider) {
        /* A prior link search may have moved provider selection; restore must
         * resolve the capture's path rather than trust a cached slot. */
        S->ui.electronic_selected=1;S->ui.electronic_body=bodies[1];
        S->ui.electronic_heading=text("l");
    }
    prep_mode=mode;expected_seq=51;
    host_span_link_result rc=host_span_link_restore_root(S,&c,51,0);
    int active_after= c.active;
    host_span_link_result want=expect?(mode==1?HOST_SPAN_LINK_NORMALIZED:HOST_SPAN_LINK_EXACT):
        HOST_SPAN_LINK_RESTORE_FAILED;
    int ok=rc==want&&select_calls==(unsigned)switch_provider&&
        prepare_calls==1&&deletes==1u+(unsigned)switch_provider&&!bad_frame;
    if(mode!=8&&mode!=6)ok=ok&&S->ui.electronic_selected==0&&
        S->ui.electronic_raw_enabled[0];
    if(expect)ok=ok&&!c.active&&is_text(&S->ui.electronic_heading,"a")&&
        is_text(&S->ui.electronic_body,"root <a href=\"word\">link</a>");
    if(!expect)ok=ok&&!active_after;
    if(!ok)fprintf(stderr,"restore mode=%u rc=%d select=%u prep=%u active=%d bad=%u head=%d body=%d prefix=%d raw=%d selected=%d actions=%zu\n",
        mode,rc,select_calls,prepare_calls,active_after,bad_frame,
        is_text(&S->ui.electronic_heading,"a"),
        is_text(&S->ui.electronic_body,"root <a href=\"word\">link</a>"),
        is_text(&S->ui.electronic_lookup_prefix,""),S->ui.electronic_raw_enabled[0],
        S->ui.electronic_selected,S->ui.window_action_count);
    done(&c);
    return !ok;
}
static int output_sticky(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    IMText w=word(),p=path0();event_mode=2;expected_seq=61;
    host_span_link_result rc=host_span_link_search(S,&c,61,&w,&p,0);
    int output_result=rc==HOST_SPAN_LINK_OUTPUT_SEEN&&output_calls==1&&search_calls==1&&
                      !c.active;
    done(&c);
    setup(); /* independent pre-existing sticky transaction observation */
    host_correction_capture c2={0};if(!capture(&c2))return 1;
    rc=host_span_link_search(S,&c2,62,&w,&p,1);
    int sticky_input=rc==HOST_SPAN_LINK_OUTPUT_SEEN&&search_calls==0;
    done(&c2);
    int ok=output_result&&sticky_input&&S->ui.window_action_count==0;
    return !ok;
}
static int action_contract(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    atok_adapter_window_actions_begin(&S->ui,1);
    action();
    IMText w=word(),p=path0();event_mode=4;expected_seq=62;
    int rc=host_span_link_search(S,&c,62,&w,&p,0);
    const atok_window_action *saved=atok_adapter_window_action_at(&S->ui,0);
    int preserved=rc==0&&saved&&saved->origin==1&&
        atok_adapter_window_action_count(&S->ui)==1&&S->ui.window_action_origin==1;
    done(&c);
    setup();if(!capture(&c))return 1;
    atok_adapter_window_actions_begin(&S->ui,1);action();
    w=word();p=path0();event_mode=3;expected_seq=63;
    int rejected=host_span_link_search(S,&c,63,&w,&p,0)==HOST_SPAN_LINK_SEARCH_FAILED&&
        atok_adapter_window_action_count(&S->ui)==1&&
        atok_adapter_window_action_at(&S->ui,0)->origin==1&&
        S->ui.window_action_origin==1;
    done(&c);
    if(!preserved||!rejected)fprintf(stderr,"actions preserved=%d rejected=%d rc=%d\n",preserved,rejected,rc);
    return !(preserved&&rejected);
}
static int restore_output_and_failure_contract(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    prep_mode=10;expected_seq=70;
    int origin_before=S->ui.window_action_origin=1;
    host_span_link_result rc=host_span_link_restore_root(S,&c,70,0);
    int output_seen=rc==HOST_SPAN_LINK_OUTPUT_SEEN&&!c.active&&output_calls==1&&
        prepare_calls==1&&S->ui.window_action_origin==(unsigned)origin_before;
    unsigned calls=events;
    rc=host_span_link_restore_root(S,&c,70,0);
    int terminal=rc==HOST_SPAN_LINK_ERROR&&events==calls;
    done(&c);

    setup();if(!capture(&c))return 1;
    prep_mode=11;expected_seq=71;S->ui.window_action_origin=1;
    rc=host_span_link_restore_root(S,&c,71,0);
    int failed=rc==HOST_SPAN_LINK_RESTORE_FAILED&&!c.active&&
        prepare_calls==1&&S->ui.window_action_origin==1&&S->ui.window_action_count==0;
    done(&c);
    return !(output_seen&&terminal&&failed);
}
static int capture_and_postcondition_contract(void)
{
    host_correction_capture c={0};setup();
    /* B1 identifies this as provenance-B (prefix erased by q26 rotation),
     * unlike initial empty-prefix provenance-A. Do not broaden this API's
     * capture gate; only assert the current unrotated capture rejects it. */
    S->ui.preedit=text("abcdefghijklmnopqrst");
    S->ui.preedit_feedback=calloc(20,sizeof(uint32_t));
    assert(S->ui.preedit_feedback);owned[owned_count++]=S->ui.preedit_feedback;
    S->ui.preedit_feedback[0]=S->ui.preedit_feedback[1]=1;
    for(int i=2;i<20;i++)S->ui.preedit_feedback[i]=2;
    S->ui.electronic_heading=text("head");
    int shape_rejected=host_correction_capture_begin(S,&c)<0&&!c.active;
    done(&c);

    setup();if(!capture(&c))return 1;
    S->ui.candidates[0]=text("candidate");
    S->ui.comments[0]=text("comment");
    int display_rejected=host_span_link_restore_root(S,&c,72,0)==HOST_SPAN_LINK_ERROR&&
        events==0&&c.active;
    host_correction_abort(S,&c);
    done(&c);

    setup();if(!capture(&c))return 1;
    S->ui.candidates[0]=text("candidate");
    S->ui.comments[0]=text("comment");
    IMText w=word(),p=path0();expected_seq=76;
    int display_search_rejected=host_span_link_search(S,&c,76,&w,&p,0)==HOST_SPAN_LINK_ERROR&&
        events==0&&c.active;
    done(&c);

    setup();if(!capture(&c))return 1;
    S->ui.visible=1;
    int hidden_rejected=host_span_link_restore_root(S,&c,73,0)==HOST_SPAN_LINK_ERROR&&events==0;
    host_correction_abort(S,&c);done(&c);

    setup();if(!capture(&c))return 1;
    S->ui.electronic_paths[1]=text("/DX");
    S->ui.electronic_selected=1;
    int unallowed_selected=host_span_link_restore_root(S,&c,78,0)==HOST_SPAN_LINK_ERROR&&
        events==0&&c.active;
    host_correction_abort(S,&c);done(&c);

    setup();if(!capture(&c))return 1;
    ++S->ui.electronic_key_generation;
    int generation_rejected=host_span_link_restore_root(S,&c,77,0)==HOST_SPAN_LINK_ERROR&&events==0;
    host_correction_abort(S,&c);done(&c);

    setup();root_slot=1;S->ui.electronic_selected=1;S->ui.electronic_key_selected=1;
    S->ui.electronic_body=bodies[1];
    if(!capture(&c))return 1;
    S->ui.electronic_selected=0;S->ui.electronic_body=bodies[0];
    S->ui.electronic_heading=text("l");
    expected_seq=74;
    host_span_link_result rc=host_span_link_restore_root(S,&c,74,0);
    int path_based=rc==HOST_SPAN_LINK_EXACT&&select_calls==1&&prepare_calls==1&&
        S->ui.electronic_selected==1&&
        is_text(&S->ui.electronic_paths[S->ui.electronic_selected],"/D1")&&
        is_text(&S->ui.electronic_body,"target body");
    done(&c);

    setup();if(!capture(&c))return 1;
    S->ui.electronic_selected=1;S->ui.electronic_body=bodies[1];
    S->ui.electronic_heading=text("l");disable_raw_on_select=1;
    expected_seq=75;
    rc=host_span_link_restore_root(S,&c,75,0);
    int raw_rejected=rc==HOST_SPAN_LINK_RESTORE_FAILED&&select_calls==1&&
        prepare_calls==0&&!c.active;
    done(&c);
    int heading_rejected=restore_mode(13,0,0)==0;
    int action_overflow_rejected=restore_mode(14,0,0)==0;
    if(!(shape_rejected&&display_rejected&&display_search_rejected&&hidden_rejected&&
         unallowed_selected&&generation_rejected&&path_based&&raw_rejected&&heading_rejected&&action_overflow_rejected))
        fprintf(stderr,"post shape=%d display=%d display-search=%d hidden=%d path-allowed=%d generation=%d path=%d raw=%d heading=%d overflow=%d\n",
            shape_rejected,display_rejected,display_search_rejected,hidden_rejected,
            unallowed_selected,generation_rejected,path_based,raw_rejected,heading_rejected,
            action_overflow_rejected);
    return !(shape_rejected&&display_rejected&&display_search_rejected&&hidden_rejected&&
             unallowed_selected&&generation_rejected&&path_based&&raw_rejected&&heading_rejected&&
             action_overflow_rejected);
}
static int input_drift_contract(void)
{
    int fail=0;
    for(int field=0;field<6;field++) {
        host_correction_capture c={0};setup();if(!capture(&c))return 1;
        switch(field) {
        case 0:S->ui.preedit.data[0]='z';break;
        case 1:S->ui.electronic_key_selected=1;break;
        case 2:S->ui.electronic_key_active=1;break;
        case 3:S->ui.focused=0;break;
        case 4:S->ui.caret++;break;
        case 5:S->ui.preedit_feedback[0]^=1u;break;
        }
        IMText w=word(),p=path0();
        int search=host_span_link_search(S,&c,80+2u*(unsigned)field,&w,&p,0)==
            HOST_SPAN_LINK_ERROR&&events==0;
        int restore=host_span_link_restore_root(S,&c,81+2u*(unsigned)field,0)==
            HOST_SPAN_LINK_ERROR&&events==0;
        if(!search||!restore)fprintf(stderr,"input drift field=%d search=%d restore=%d events=%u\n",
                                     field,search,restore,events);
        fail|=!search||!restore;done(&c);
    }
    return fail;
}
static int search_preconditions_contract(void)
{
    int fail=0;
    for(int field=0;field<4;field++) {
        host_correction_capture c={0};setup();if(!capture(&c))return 1;
        IMText w=word(),p=path0();
        if(field==0)S->ui.electronic_heading=text("changed");
        if(field==1)S->ui.electronic_body=text("alternate <a href=\"word\">link</a>");
        if(field==2) {
            p.encoding=UTF16_CODESET;p.char_length=3;
            p.text.utf_chars=alternate_expected_path;
        }
        if(field==3) p.text.utf_chars=paths[1].data;
        int rejected=host_span_link_search(S,&c,100u+(unsigned)field,&w,&p,0)==
            HOST_SPAN_LINK_ERROR&&events==0&&select_calls==0&&c.active;
        if(!rejected)fprintf(stderr,"search precondition field=%d rc/events mismatch\n",field);
        fail|=!rejected;done(&c);
    }
    return fail;
}
static int search_postconditions_contract(void)
{
    int fail=0;
    const unsigned modes[]={9,8,11,10};
    const char *names[]={"input-drift","revision-stale","provider-reorder","invalid-body"};
    for(size_t i=0;i<sizeof modes/sizeof modes[0];i++) {
        host_correction_capture c={0};setup();if(!capture(&c))return 1;
        IMText w=word(),p=path0();event_mode=modes[i];expected_seq=110+(uint32_t)i;
        host_span_link_result rc=host_span_link_search(S,&c,expected_seq,&w,&p,0);
        int rejected=rc==HOST_SPAN_LINK_SEARCH_FAILED&&c.active&&events==1;
        if(!rejected)fprintf(stderr,"search postcondition %s rc=%d active=%d events=%u\n",
                             names[i],rc,c.active,events);
        fail|=!rejected;done(&c);
    }
    return fail;
}
static int sequence_history_contract(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    IMText w=word(),p=path0();event_mode=0;expected_seq=120;
    int first=host_span_link_search(S,&c,120,&w,&p,0)==HOST_SPAN_LINK_SEARCH_FAILED;
    expected_seq=121;
    int second=host_span_link_search(S,&c,121,&w,&p,0)==HOST_SPAN_LINK_SEARCH_FAILED;
    unsigned before=events;
    int old_search=host_span_link_search(S,&c,120,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==before;
    int collide_prepare=host_span_link_restore_root(S,&c,121,0)==HOST_SPAN_LINK_ERROR&&events==before;
    int old_prepare=host_span_link_restore_root(S,&c,119,0)==HOST_SPAN_LINK_ERROR&&events==before;
    int next=host_span_link_restore_root(S,&c,122,0)==HOST_SPAN_LINK_EXACT&&events==before+1;
    done(&c);
    if(!(first&&second&&old_search&&collide_prepare&&old_prepare&&next))
        fprintf(stderr,"sequence history first=%d second=%d old-search=%d collide=%d old-prep=%d next=%d events=%u\n",
            first,second,old_search,collide_prepare,old_prepare,next,events);
    return !(first&&second&&old_search&&collide_prepare&&old_prepare&&next);
}
static int sequence_range_contract(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    IMText w=word(),p=path0();event_mode=5;
    expected_seq=UINT32_MAX;
    int search_max=host_span_link_search(S,&c,UINT32_MAX,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    expected_seq=(uint32_t)INT_MAX+1u;
    int search_over_int=host_span_link_search(S,&c,expected_seq,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    expected_seq=(uint32_t)INT_MAX;
    int search_int_max=host_span_link_search(S,&c,expected_seq,&w,&p,0)==HOST_SPAN_LINK_ERROR&&events==0;
    expected_seq=(uint32_t)INT_MAX-1u;
    int search_int_max_minus1=host_span_link_search(S,&c,expected_seq,&w,&p,0)==
        HOST_SPAN_LINK_ERROR&&events==0;
    done(&c);

    setup();if(!capture(&c))return 1;
    event_mode=5;
    w=word();p=path0();
    expected_seq=(uint32_t)INT_MAX-2u;
    host_span_link_result search_last_rc=host_span_link_search(S,&c,expected_seq,&w,&p,0);
    int search_last_valid=search_last_rc==HOST_SPAN_LINK_EXACT&&events==1&&c.active;
    expected_seq=(uint32_t)INT_MAX-1u;
    host_span_link_result restore_after_rc=host_span_link_restore_root(S,&c,expected_seq,0);
    int restore_after_search=restore_after_rc==HOST_SPAN_LINK_EXACT&&events==2&&prepare_calls==1;
    done(&c);

    setup();if(!capture(&c))return 1;
    expected_seq=(uint32_t)INT_MAX;
    int restore_int_max=host_span_link_restore_root(S,&c,expected_seq,0)==
        HOST_SPAN_LINK_ERROR&&events==0&&c.active;
    expected_seq=(uint32_t)INT_MAX-1u;
    int restore_int_max_minus1=host_span_link_restore_root(S,&c,expected_seq,0)==
        HOST_SPAN_LINK_EXACT&&events==1&&prepare_calls==1;
    done(&c);
    if(!(search_max&&search_over_int&&search_int_max&&search_int_max_minus1&&
         search_last_valid&&restore_after_search&&restore_int_max&&restore_int_max_minus1))
        fprintf(stderr,"sequence range uintmax=%d overint=%d intmax=%d intmax-1=%d last=%d(%d) restore=%d(%d) restore-max=%d restore-max-1=%d ev=%u bad=%u\n",
            search_max,search_over_int,search_int_max,search_int_max_minus1,
            search_last_valid,search_last_rc,restore_after_search,restore_after_rc,
            restore_int_max,restore_int_max_minus1,events,bad_frame);
    return !(search_max&&search_over_int&&search_int_max&&search_int_max_minus1&&
             search_last_valid&&restore_after_search&&restore_int_max&&restore_int_max_minus1);
}
static int output_sequence_overflow_contract(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    S->output_sequence_overflow=1;
    IMText w=word(),p=path0();
    int search=host_span_link_search(S,&c,140,&w,&p,0)==HOST_SPAN_LINK_OUTPUT_SEEN&&
        !c.active&&events==0;
    done(&c);

    setup();if(!capture(&c))return 1;
    S->output_sequence_overflow=1;
    int restore=host_span_link_restore_root(S,&c,141,0)==HOST_SPAN_LINK_OUTPUT_SEEN&&
        !c.active&&events==0;
    done(&c);
    return !(search&&restore);
}
static int output_and_select_contract(void)
{
    host_correction_capture c={0};setup();if(!capture(&c))return 1;
    expected_seq=130;
    int sticky=host_span_link_restore_root(S,&c,130,1)==HOST_SPAN_LINK_OUTPUT_SEEN&&
        events==0&&c.active;
    done(&c);

    setup();root_slot=1;S->ui.electronic_selected=1;S->ui.electronic_key_selected=1;
    S->ui.electronic_body=bodies[1];if(!capture(&c))return 1;
    S->ui.electronic_selected=0;S->ui.electronic_body=bodies[0];
    select_output=1;expected_seq=131;
    host_span_link_result rc=host_span_link_restore_root(S,&c,131,0);
    int select_output_stops=rc==HOST_SPAN_LINK_OUTPUT_SEEN&&select_calls==1&&
        prepare_calls==0&&!c.active&&output_calls==1;
    select_output=0;done(&c);

    setup();root_slot=1;S->ui.electronic_selected=1;S->ui.electronic_key_selected=1;
    S->ui.electronic_body=bodies[1];if(!capture(&c))return 1;
    S->ui.electronic_selected=0;S->ui.electronic_body=bodies[0];
    bad_select_action=1;expected_seq=132;
    rc=host_span_link_restore_root(S,&c,132,0);
    int bad_action_stops=rc==HOST_SPAN_LINK_RESTORE_FAILED&&select_calls==1&&
        prepare_calls==0&&!c.active;
    bad_select_action=0;done(&c);
    return !(sticky&&select_output_stops&&bad_action_stops);
}
static int type22_capture_and_mapping_contract(void)
{
    setup();
    host_correction_capture c={0},linked={0};
    S->ui.preedit=text("a");
    S->ui.caret=1;
    S->ui.preedit_feedback[0]=1;
    S->ui.electronic_heading=text("a");
    S->ui.electronic_lookup_prefix=text("a");
    S->ui.electronic_key_granted=0;
    S->ui.electronic_key_active=0;
    S->ui.electronic_key_granted=1;
    int grant_rejected=host_type22_capture_begin(S,&c)<0&&!c.active;
    S->ui.electronic_key_granted=0;
    S->ui.preedit_feedback[0]=2;
    int feedback_rejected=host_type22_capture_begin(S,&c)<0&&!c.active;
    S->ui.preedit_feedback[0]=1;
    S->ui.caret=2;
    int caret_rejected=host_type22_capture_begin(S,&c)<0&&!c.active;
    S->ui.caret=1;
    int captured=host_type22_capture_begin(S,&c)==0&&c.active&&
        c.capture_class==1&&c.feedback_count==1&&
        host_correction_verify(S,&c,0)==HOST_CORRECTION_EXACT;
    host_type22_publish_token token={
        HOST_TYPE22_PUBLISH_TOKEN_MAGIC,0,1,1,1};
    IMText slots[2]={path0(),{.encoding=UTF16_CODESET,.char_length=3}};
    static UTFCHAR p1[]={'/','D','1'};
    slots[1].text.utf_chars=p1;
    static UTFCHAR forged[]={'/','X'};
    IMText bad_slots[2]={{.encoding=UTF16_CODESET,.char_length=2},
        {.encoding=UTF16_CODESET,.char_length=3}};
    bad_slots[0].text.utf_chars=forged;
    bad_slots[1].text.utf_chars=p1;
    int forged_rejected=captured&&host_span_link_publish_type22_root(
        S,&c,&token,88,0,bad_slots,2)<0&&!S->span_link_root.valid;
    host_type22_publish_token failed_token=token;
    failed_token.audio_succeeded=0;
    int audio_rejected=captured&&host_span_link_publish_type22_root(
        S,&c,&failed_token,88,0,slots,2)<0&&!S->span_link_root.valid;
    failed_token=token;failed_token.reply_succeeded=0;
    int reply_rejected=captured&&host_span_link_publish_type22_root(
        S,&c,&failed_token,88,0,slots,2)<0&&!S->span_link_root.valid;
    int wrong_root_rejected=captured&&host_span_link_publish_type22_root(
        S,&c,&token,88,1,slots,2)<0&&!S->span_link_root.valid;
    int published=captured&&host_span_link_publish_type22_root(
        S,&c,&token,88,0,slots,2)==0;
    host_span_link_lease lease={0};
    int leased=published&&host_span_link_lease_acquire(S,&lease)==0&&
        lease.origin_request==88&&
        host_span_link_lease_capture(S,&lease,&linked)==0&&
        linked.capture_class==1&&linked.link_slot_count==2&&
        linked.link_source_index==0&&linked.link_slot_allowed[0]>=0&&
        linked.link_slot_allowed[1]>=0;
    uint32_t origin=0;
    leased=leased&&host_span_link_lease_origin_request(S,&lease,&origin)==0&&origin==88;
    if(leased) {
        S->ui.preedit_feedback[0]=2;
        leased=host_span_link_lease_revalidate(S,&lease)<0;
    }
    host_span_link_lease_clear(&lease);
    host_correction_clear(&linked);
    done(&c);
    int output_stops=0;
    setup();
    S->ui.preedit=text("a");S->ui.preedit_feedback[0]=1;
    S->ui.electronic_heading=text("a");S->ui.electronic_lookup_prefix=text("a");
    S->ui.electronic_key_granted=0;S->ui.electronic_key_active=0;
    slots[0]=path0();
    host_correction_capture out_capture={0};
    int out_ok=host_type22_capture_begin(S,&out_capture)==0;
    host_type22_publish_token out_token={
        HOST_TYPE22_PUBLISH_TOKEN_MAGIC,0,1,1,1};
    out_ok=out_ok&&host_span_link_publish_type22_root(
        S,&out_capture,&out_token,89,0,slots,2)==0;
    host_span_link_lease out_lease={0};
    out_ok=out_ok&&host_span_link_lease_acquire(S,&out_lease)==0;
    if(out_ok) {
        host_output_observed(S,ATOK_COMMIT,NULL);
        output_stops=host_span_link_lease_revalidate(S,&out_lease)<0&&
            !S->span_link_root.valid;
    }
    host_span_link_lease_clear(&out_lease);
    done(&out_capture);
    int restore_fail=0;
    setup();
    S->ui.preedit=text("a");S->ui.preedit_feedback[0]=1;
    S->ui.electronic_heading=text("a");S->ui.electronic_lookup_prefix=text("a");
    S->ui.electronic_key_granted=0;S->ui.electronic_key_active=0;
    slots[0]=path0();
    host_correction_capture root={0},operation={0};
    int restore_setup=host_type22_capture_begin(S,&root)==0&&
        host_span_link_publish_type22_root(S,&root,&token,90,0,slots,2)==0;
    host_span_link_lease restore_lease={0};
    restore_setup=restore_setup&&host_span_link_lease_acquire(S,&restore_lease)==0&&
        host_span_link_lease_capture(S,&restore_lease,&operation)==0;
    if(restore_setup) {
        IMText w=word(),p=path0();
        event_mode=5;expected_seq=200;
        host_span_link_result searched=host_span_link_search(S,&operation,200,&w,&p,0);
        expected_seq=203;prep_mode=5;
        host_span_link_result restored=searched==HOST_SPAN_LINK_EXACT?
            host_span_link_restore_root_ordered(S,&operation,202,0):searched;
        restore_fail=searched==HOST_SPAN_LINK_EXACT&&
            restored==HOST_SPAN_LINK_RESTORE_FAILED&&prepare_calls==1&&
            !operation.active&&!S->output_sequence_overflow;
    }
    host_span_link_lease_clear(&restore_lease);
    host_correction_clear(&operation);
    host_span_link_invalidate(S);
    done(&root);
    return !(grant_rejected&&feedback_rejected&&caret_rejected&&captured&&
        forged_rejected&&audio_rejected&&reply_rejected&&wrong_root_rejected&&
        published&&leased&&out_ok&&output_stops&&
        restore_setup&&restore_fail);
}
int main(void)
{
    int fail=0,rc;
#define RUN(label,expr) do { rc=(expr); fprintf(stderr,"%s %s\n",rc?"FAIL":"PASS",label); fail|=rc; } while(0)
    RUN("search-contract",search_contract());
    RUN("search-rejects",search_rejects());
    RUN("restore-empty-exact",restore_mode(0,1,0));
    RUN("restore-empty-normalized",restore_mode(1,1,0));
    RUN("restore-prefix-mismatch",restore_mode(2,0,0));
    RUN("restore-prefix-overflow",restore_mode(3,0,0));
    RUN("restore-body-mismatch",restore_mode(5,0,0));
    RUN("restore-raw-disabled",restore_mode(6,0,0));
    RUN("restore-selected-mismatch",restore_mode(8,0,0));
    RUN("restore-provider-switch",restore_mode(0,1,1));
    RUN("restore-nonempty-exact",restore_mode(15,1,0));
    RUN("restore-nonempty-prefix",restore_mode(12,0,0));
    RUN("output-sticky",output_sticky());
    RUN("window-actions",action_contract());
    RUN("restore-output-failure",restore_output_and_failure_contract());
    RUN("capture-postconditions",capture_and_postcondition_contract());
    RUN("input-drift",input_drift_contract());
    RUN("search-preconditions",search_preconditions_contract());
    RUN("search-postconditions",search_postconditions_contract());
    RUN("sequence-history",sequence_history_contract());
    RUN("sequence-range",sequence_range_contract());
    RUN("output-sequence-overflow",output_sequence_overflow_contract());
    RUN("output-select",output_and_select_contract());
    RUN("type22-capture-mapping",type22_capture_and_mapping_contract());
#undef RUN
    return fail?1:0;
}
