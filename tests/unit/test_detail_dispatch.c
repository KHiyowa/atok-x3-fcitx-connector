#define _GNU_SOURCE
#define main detail_dispatch_entry
#include "../../src/worker/main.c"
#undef main
#include "../../src/worker/worker_dictionary.c"
#include <assert.h>

static host_session session;
static host_session other_session;
static int quarantine_test_two_sessions;
static uint32_t types[16], requests[16], sessions[16], codes[16];
static unsigned count;
static unsigned char last_commit[65536];
static uint32_t last_commit_length;
/* Last reply payload, regardless of type. Additive capture for tests that need
 * to validate structured replies other than COMMIT. Only the first reply after
 * reset() is retained, so structured replies can be inspected before the
 * trailing SNAPSHOT/DONE overwrite the buffer. */
static unsigned char last_payload[65536];
static uint32_t last_payload_length, last_payload_type;
static unsigned char quarantine_snapshot[65536];
static uint32_t quarantine_snapshot_length;
static int simulate_cache_key;
static int quarantine_test_recover, quarantine_test_recover_fail, quarantine_test_recover_emit, quarantine_test_recover_other_emit, quarantine_host_key_calls;
static int quarantine_host_lookup_calls;
static int quarantine_test_destroy, quarantine_test_create;
static int quarantine_test_create_unfocus;
static unsigned quarantine_host_destroy_calls, quarantine_host_create_calls;
static unsigned quarantine_host_focus_calls;
static int quarantine_host_focus_value;
static int quarantine_host_focus_result;
host_session *host_find(uint32_t id) { return id==7 ? &session : id==8&&quarantine_test_two_sessions ? &other_session : NULL; }
host_session *host_slot(int index) { return index==0 ? &session : index==1&&quarantine_test_two_sessions ? &other_session : NULL; }
int host_open(const char *m,atok_output_fn o) { (void)m;(void)o;return 0; }
int host_create(uint32_t id) { (void)id;++quarantine_host_create_calls;if(quarantine_test_create_unfocus)session.ui.focused=0;return quarantine_test_create?0:-1; }
int host_destroy(uint32_t id) { (void)id;++quarantine_host_destroy_calls;return quarantine_test_destroy?0:-1; }
int host_focus(uint32_t id,int f) { (void)id;++quarantine_host_focus_calls;quarantine_host_focus_value=f;if(!quarantine_host_focus_result&&id==7)session.ui.focused=f;return quarantine_host_focus_result; }
int host_key(uint32_t id,int c,int ch,int m)
{
    ++quarantine_host_key_calls;
    if(id==8&&quarantine_test_two_sessions)return 0;
    if(id==7 && quarantine_test_recover && c==27 && ch==0xff1b && !m) {
        if(quarantine_test_recover_fail)return -1;
        if(quarantine_test_recover_emit)output(&session,ATOK_COMMIT,NULL);
        if(quarantine_test_recover_other_emit)output(&other_session,ATOK_FORWARD_KEY,NULL);
        session.ui.focused=1;
        session.ui.visible=session.ui.total=session.ui.ordinal=0;
        session.ui.page_count=session.ui.page_ordinal=session.ui.page_start=0;
        session.ui.preedit=(atok_text){0};
        session.ui.electronic_selected=-1;
        session.ui.electronic_heading=(atok_text){0};
        session.ui.electronic_body=(atok_text){0};
        session.ui.electronic_lookup_prefix=(atok_text){0};
        session.ui.electronic_key_active=0;
        return 0;
    }
    (void)c;(void)ch;(void)m;
    if(id!=7||!simulate_cache_key)return -1;
    static UTFCHAR preedit[]={'c','x'},prefix[]={'c'},heading[]={'c'},name[]={'D'},path[]={'p'},body[]={'B'};
    static uint32_t feedback[]={1,2};
    session.ui.focused=1;session.ui.visible=0;
    session.ui.total=session.ui.ordinal=session.ui.page_count=session.ui.page_ordinal=session.ui.page_start=0;
    session.ui.preedit=(atok_text){preedit,2};session.ui.preedit_feedback=feedback;
    session.ui.electronic_count=1;session.ui.electronic_selected=0;
    session.ui.electronic_raw_enabled[0]=1;
    session.ui.electronic_names[0]=(atok_text){name,1};
    session.ui.electronic_paths[0]=(atok_text){path,1};
    session.ui.electronic_lookup_prefix=(atok_text){prefix,1};
    session.ui.electronic_heading=(atok_text){heading,1};
    session.ui.electronic_body=(atok_text){body,1};
    ++session.ui.electronic_metadata_revision;++session.ui.electronic_body_revision;
    session.ui.electronic_key_observed=7;
    return 0;
}
int host_lookup(uint32_t id,int a,int o) { (void)id;(void)a;(void)o;++quarantine_host_lookup_calls;return -1; }
#ifndef ATOK_PREDICTION_DISPATCH_FIXTURE
int host_prediction_select(uint32_t id,uint32_t selection) { (void)id;(void)selection;return -1; }
#endif
static int ensure_calls, ensure_result=0, ensure_ordinal, ensure_fault;
void host_current_span_scope(uint32_t id,int active)
{ assert(id==7);assert(active==0||active==1); }
int host_correction_capture_begin(host_session *s,host_correction_capture *c)
{ (void)s;(void)c;return -1; }
int host_correction_select(host_session *s,host_correction_capture *c,uint32_t seq,const IMText *path)
{ (void)s;(void)c;(void)seq;(void)path;return -1; }
int host_correction_restore(host_session *s,host_correction_capture *c,uint32_t seq)
{ (void)s;(void)c;(void)seq;return -1; }
int host_correction_republish(host_session *s,host_correction_capture *c,uint32_t ordinal,uint32_t seq)
{ (void)s;(void)c;(void)ordinal;(void)seq;return 0; }
host_correction_result host_correction_verify(const host_session *s,const host_correction_capture *c,int output_seen)
{ (void)s;(void)c;(void)output_seen;return HOST_CORRECTION_ERROR; }
void host_correction_abort(host_session *s,host_correction_capture *c)
{ (void)s;(void)c; }
void host_span_link_invalidate(host_session *s) { (void)s; }
int host_span_link_publish_root(host_session *s,const host_correction_capture *c,
                                const host_span_link_publish_token *token)
{ (void)s;(void)c;(void)token;return -1; }
int host_ensure_detail(uint32_t id,uint32_t ordinal)
{
    (void)id; ++ensure_calls; ensure_ordinal=(int)ordinal;
    if(ensure_fault==1) output(&session,ATOK_COMMIT,NULL);
    if(ensure_fault==2) output(&session,ATOK_FORWARD_KEY,NULL);
    if(ensure_fault==3) ++session.ui.ordinal;
    if(ensure_fault==4 || ensure_fault==5) {
        static UTFCHAR name[]={'D'},path[]={'/','d'},body[]={'b'},wrong[]={'q'};
        session.ui.electronic_count=1;session.ui.electronic_selected=0;
        session.ui.electronic_names[0]=(atok_text){name,1};
        session.ui.electronic_paths[0]=(atok_text){path,2};
        session.ui.electronic_enabled[0]=session.ui.electronic_raw_enabled[0]=1;
        session.ui.electronic_heading=ensure_fault==5?(atok_text){wrong,1}:session.ui.preedit;
        session.ui.electronic_body=(atok_text){body,1};
        ++session.ui.electronic_metadata_revision;++session.ui.electronic_body_revision;
    }
    return ensure_result;
}
void host_current_span_resource_scope(uint32_t id,const IMText *path,int active)
{ (void)id;(void)path;(void)active; }
int host_basic_dictionary_prepare(uint32_t id,uint32_t ordinal,uint32_t sequence)
{ (void)id;(void)ordinal;(void)sequence;return -1; }
int host_basic_dictionary_select(uint32_t id,uint32_t ordinal,uint32_t sequence,int index,IMText *path)
{ (void)id;(void)ordinal;(void)sequence;(void)index;(void)path;return -1; }
int host_basic_dictionary_availability(uint32_t id,uint32_t ordinal,uint32_t sequence,IMAuxDrawCallbackStruct **reply)
{ (void)id;(void)ordinal;(void)sequence;(void)reply;return -1; }
int host_basic_dictionary_search(uint32_t id,uint32_t ordinal,uint32_t sequence,IMText *word)
{ (void)id;(void)ordinal;(void)sequence;(void)word;return -1; }
int host_aux_get(uint32_t id,int i,int ni,const int *v,int ns,IMText *t,IMAuxDrawCallbackStruct **r)
{
    /* Positive page-less span fixtures have a body whose only raw resource is
       the mandatory empty BASE key. Model a valid BasicAux raw reply for it. */
    static int values[5+4*32];
    static IMText strings[34];
    static IMAuxDrawCallbackStruct reply;
    if ((ensure_fault!=4&&ensure_fault!=5&&!simulate_cache_key)||id!=7||i!=1||ns!=1||!t||!r||
        !v||ni<7||v[0]!=ni||v[1]!=1||(uint32_t)v[2]!=0x8c200011u||
        v[4]<1||v[4]>32||ni!=5+2*v[4]||ni>69||t->char_length<1) return -1;
    int keys=v[4];
    values[0]=5+4*keys;values[1]=keys+2;values[2]=(int)0x8c300011u;values[3]=0;values[4]=keys;
    strings[0]=*t;
    for(int k=0;k<keys;k++) {
        int off=5+4*k;
        values[off]=v[5+2*k];values[off+1]=v[6+2*k];
        values[off+2]=0;values[off+3]=1;
        strings[k+1]=(IMText){.encoding=UTF16_CODESET};
    }
    strings[keys+1]=(IMText){.encoding=UTF16_CODESET};
    reply=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,5+4*keys,values,keys+2,strings};
    *r=&reply;return 0;
}
void host_aux_get_done(uint32_t id) { (void)id; }
int host_aux_set(uint32_t id,int i,int ni,const int *v,int ns,IMText *t)
{ (void)id;(void)i;(void)ni;(void)v;(void)ns;(void)t;return -1; }
void host_close(void) {}
uint32_t wire_u32(const unsigned char *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t v) { p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd; assert(count<16); types[count]=type;requests[count]=req;sessions[count]=sid;
    if(count==0 && n && n<=sizeof(last_payload)) { memcpy(last_payload,data,n); last_payload_length=n; last_payload_type=type; }
    if(type==W_SNAPSHOT&&sid==7&&n<=sizeof(quarantine_snapshot)) {
        memcpy(quarantine_snapshot,data,n);quarantine_snapshot_length=n;
    }
    if(type==W_COMMIT) { assert(n<=sizeof(last_commit)); memcpy(last_commit,data,n); last_commit_length=n; }
    codes[count]=data&&n==4?wire_u32(data):0;count++;return 0;
}
static void reset(void) { count=0; last_commit_length=0; last_payload_length=0; last_payload_type=0; }
/* Exercise the real output() suppression through the re-entrant dictionary
 * query scope: COMMIT/FORWARD emitted by a nested helper are dropped, remain
 * flagged after the inner end, and are released only once the outermost scope
 * has ended. */
static void dictionary_scope_output_suppression(void)
{
    UTFCHAR unit[]={'x'};
    IMText text={.encoding=UTF16_CODESET,.char_length=1};
    text.text.utf_chars=unit;
    IMKeyEventStruct key={0};
    reset();
    peer=1;
    dictionary_query_begin();
    output(&session,ATOK_COMMIT,&text);
    output(&session,ATOK_FORWARD_KEY,&key);
    dictionary_query_begin();
    output(&session,ATOK_COMMIT,&text);
    dictionary_query_end();
    assert(worker_dictionary_query_active());
    output(&session,ATOK_FORWARD_KEY,&key);
    assert(worker_dictionary_query_output_seen());
    assert(count==0);
    dictionary_query_end();
    assert(!worker_dictionary_query_active());
    assert(worker_dictionary_query_output_seen());
    dictionary_query_begin();
    assert(!worker_dictionary_query_output_seen());
    dictionary_query_end();
    reset();
    output(&session,ATOK_COMMIT,&text);
    assert(count==1&&types[0]==W_COMMIT);
    reset();
}
#ifndef ATOK_DETAIL_DISPATCH_MAIN
#define ATOK_DETAIL_DISPATCH_MAIN main
#endif
int ATOK_DETAIL_DISPATCH_MAIN(void)
{
    UTFCHAR word[]={'w'}, note[]={'n'};
    session.id=7; session.ui.focused=session.ui.visible=session.ui.homonym_visible=1;
    session.ui.page_count=session.ui.page_ordinal=1; session.ui.total=session.ui.ordinal=1;
    session.ui.candidates[0]=(atok_text){word,1};session.ui.homonym_count=1;
    session.ui.homonym_words[0]=(atok_text){word,1};session.ui.homonym_notes[0]=(atok_text){note,1};
    peer=1;request_id=50;gui_role[0]=ROLE_NORMAL;
    unsigned char schema[4]={0,0,0,1};
    /* Recovery notice must not replace the clean snapshot: the client needs
     * both to resume the affected input session safely. */
    worker_test_set_input_quarantine(7,1,1);
    quarantine_test_recover=1;
    unsigned char escape_payload[12]={0,0,0,27,0,0,0xff,0x1b,0,0,0,0};
    wire_message escape={W_KEY,50,7,12,escape_payload};
    assert(dispatch(&escape)==0);
    int got_notice=0,got_snapshot=0,got_done=0;
    for(unsigned i=0;i<count;++i) {
        got_notice|=types[i]==W_INPUT_QUARANTINED;
        got_snapshot|=types[i]==W_SNAPSHOT;
        got_done|=types[i]==W_DONE;
    }
    assert(got_notice&&got_snapshot&&got_done);
    assert(quarantine_host_key_calls==1&&!input_is_quarantined(7));
    assert(count==3&&types[0]==W_INPUT_QUARANTINED&&
           types[1]==W_SNAPSHOT&&types[2]==W_DONE);
    assert(sessions[0]==7&&requests[0]==escape.request);
    assert(last_payload_type==W_INPUT_QUARANTINED);
    assert(last_payload_length==8&&wire_u32(last_payload)==1&&
           wire_u32(last_payload+4)==2);
    assert(quarantine_snapshot_length==52);
    for(unsigned i=0;i<8;++i)assert(wire_u32(quarantine_snapshot+4*i)==(i==0?1u:0u));
    for(unsigned i=4;i<8;i++)assert(wire_u32(quarantine_snapshot+4*i)==0);
    assert(wire_u32(quarantine_snapshot+32)==0);
    reset();
    quarantine_test_recover=0;
    worker_test_set_input_quarantine(7,1,1);
    quarantine_test_two_sessions=1;
    other_session.id=8;other_session.ui.focused=1;gui_role[1]=ROLE_NORMAL;
    int other_key_before=quarantine_host_key_calls;
    unsigned char other_key_payload[12]={0,0,0,1,0,0,0,0,0,0,0,0};
    wire_message other_key={W_KEY,39,8,12,other_key_payload};
    assert(dispatch(&other_key)==0);
    assert(quarantine_host_key_calls==other_key_before+1&&input_is_quarantined(7));
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_INPUT_QUARANTINED);
    reset();
    quarantine_test_recover=1;quarantine_test_recover_other_emit=1;
    wire_message recovery_with_other_output={W_KEY,38,7,12,escape_payload};
    assert(dispatch(&recovery_with_other_output)==0);
    assert(input_is_quarantined(7));
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD&&types[i]!=W_INPUT_QUARANTINED);
    quarantine_test_recover=0;quarantine_test_recover_other_emit=0;
    reset();
    quarantine_test_two_sessions=0;
    int host_keys_before=quarantine_host_key_calls;
    unsigned char quarantined_key_payload[12]={0,0,0,1,0,0,0,0,0,0,0,0};
    wire_message quarantined_key={W_KEY,46,7,12,quarantined_key_payload};
    assert(dispatch(&quarantined_key)==0);
    assert(quarantine_host_key_calls==host_keys_before&&input_is_quarantined(7));
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD&&types[i]!=W_INPUT_QUARANTINED);
    reset();
    wire_message blocked_lookup={W_LOOKUP,45,7,8,(unsigned char[8]){0,0,0,2,0,0,0,1}};
    int lookups_before=quarantine_host_lookup_calls;
    assert(dispatch(&blocked_lookup)==0);
    assert(quarantine_host_lookup_calls==lookups_before&&input_is_quarantined(7));
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();
    quarantine_test_recover=1;quarantine_test_recover_fail=1;
    escape.request=44;
    assert(dispatch(&escape)==0);
    assert(input_is_quarantined(7));
    assert(count==2&&types[0]==W_SNAPSHOT&&types[1]==W_DONE&&codes[1]==0);
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_INPUT_QUARANTINED);
    reset();
    quarantine_test_recover_fail=0;quarantine_test_recover_emit=1;escape.request=42;
    assert(dispatch(&escape)==0);
    assert(input_is_quarantined(7));
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD&&types[i]!=W_INPUT_QUARANTINED);
    reset();
    quarantine_test_recover_emit=0;
    quarantine_test_recover_fail=0;escape.request=43;
    assert(dispatch(&escape)==0);
    assert(!input_is_quarantined(7));
    assert(quarantine_notice_capable(7)==1);
    worker_test_set_input_quarantine(7,1,1);
    assert(input_is_quarantined(7)&&quarantine_notice_capable(7)==1);
    quarantine_test_recover=0;
    reset();
    worker_test_set_input_quarantine(7,1,0);
    quarantine_test_recover=1;escape.request=41;
    assert(dispatch(&escape)==0);
    assert(!input_is_quarantined(7));
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_INPUT_QUARANTINED);
    quarantine_test_recover=0;
    reset();
    worker_test_set_input_quarantine(7,1,1);
    quarantine_test_destroy=1;
    wire_message destroy={W_DESTROY,40,7,0,NULL};
    assert(dispatch(&destroy)==0);
    assert(!input_is_quarantined(7));
    assert(quarantine_notice_capable(7)==0);
    worker_test_set_input_quarantine(7,1,1);
    assert(input_is_quarantined(7)&&quarantine_notice_capable(7)==1);
    worker_test_set_input_quarantine(7,0,0);
    set_notice_capability(7,0);
    quarantine_test_destroy=0;
    reset();
    /* Strict Escape recovery can fail when the LE has nothing left to cancel
     * and forwards the key.  One Escape must still restore input: the worker
     * discards the unproven session and rebuilds the same id. */
    quarantine_host_destroy_calls=0;quarantine_host_create_calls=0;
    quarantine_host_focus_calls=0;quarantine_host_focus_value=-1;
    worker_test_set_input_quarantine(7,1,1);
    quarantine_test_recover=1;quarantine_test_recover_emit=1;
    quarantine_test_destroy=1;quarantine_test_create=1;
    request_id=escape.request=48;
    assert(dispatch(&escape)==0);
    assert(!input_is_quarantined(7));
    assert(quarantine_host_destroy_calls==1&&quarantine_host_create_calls==1);
    /* The rebuilt LE session must be usable again: the worker restores the
     * focus the discarded session held and keeps the slot's ordinary role. */
    assert(quarantine_host_focus_calls==1&&quarantine_host_focus_value==1);
    assert(ordinary_session(7));
    assert(count==3&&types[0]==W_INPUT_QUARANTINED&&types[1]==W_SNAPSHOT&&types[2]==W_DONE);
    assert(sessions[0]==7&&requests[0]==escape.request);
    assert(last_payload_type==W_INPUT_QUARANTINED);
    assert(last_payload_length==8&&wire_u32(last_payload)==1&&wire_u32(last_payload+4)==2);
    quarantine_test_recover=0;quarantine_test_recover_emit=0;
    quarantine_test_destroy=0;quarantine_test_create=0;
    reset();
    /* A recreated session must remain quarantined if restoring focus fails. */
    session.ui.focused=1;
    quarantine_host_focus_result=-1;
    worker_test_set_input_quarantine(7,1,1);
    quarantine_test_recover=1;quarantine_test_recover_emit=1;
    quarantine_test_destroy=1;quarantine_test_create=1;
    quarantine_test_create_unfocus=1;quarantine_test_recover_fail=1;
    request_id=escape.request=148;
    assert(dispatch(&escape)==0);
    assert(input_is_quarantined(7) && !session.ui.focused);
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_INPUT_QUARANTINED);
    /* A second failed restoration still cannot release quarantine. */
    request_id=escape.request=149;
    assert(dispatch(&escape)==0);
    assert(input_is_quarantined(7) && !session.ui.focused);
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_INPUT_QUARANTINED);
    quarantine_host_focus_result=0;
    request_id=escape.request=150;
    assert(dispatch(&escape)==0);
    assert(!input_is_quarantined(7) && session.ui.focused);
    quarantine_test_create_unfocus=0;quarantine_test_recover_fail=0;
    quarantine_test_recover=0;quarantine_test_recover_emit=0;
    quarantine_test_destroy=0;quarantine_test_create=0;
    worker_test_set_input_quarantine(7,0,0);
    reset();
    /* A rebuild the host refuses must keep the session protected. */
    quarantine_host_destroy_calls=0;quarantine_host_create_calls=0;
    quarantine_host_focus_calls=0;quarantine_host_focus_value=-1;
    worker_test_set_input_quarantine(7,1,1);
    quarantine_test_recover=1;quarantine_test_recover_emit=1;
    quarantine_test_destroy=1;
    request_id=escape.request=49;
    assert(dispatch(&escape)==0);
    assert(input_is_quarantined(7));
    assert(!quarantine_host_create_calls||!quarantine_host_focus_calls);
    for(unsigned i=0;i<count;i++)assert(types[i]!=W_INPUT_QUARANTINED);
    int saw_engine_error=0,saw_failed_done=0;
    for(unsigned i=0;i<count;i++) {
        if(types[i]==W_ERROR&&codes[i]==E_ENGINE)saw_engine_error=1;
        if(types[i]==W_DONE&&codes[i]==E_ENGINE)saw_failed_done=1;
    }
    assert(saw_engine_error&&saw_failed_done);
    /* The failed rebuild must leave a recoverable quarantine, not a false
     * success; a later Escape can still prove and release it normally. */
    reset();
    quarantine_test_recover_emit=0;
    request_id=escape.request=50;
    assert(dispatch(&escape)==0);
    assert(!input_is_quarantined(7));
    int saw_recovery_notice=0,saw_success_done=0;
    for(unsigned i=0;i<count;i++) {
        if(types[i]==W_INPUT_QUARANTINED)saw_recovery_notice=1;
        if(types[i]==W_DONE&&codes[i]==0)saw_success_done=1;
    }
    assert(saw_recovery_notice&&saw_success_done);
    quarantine_test_recover=0;quarantine_test_recover_emit=0;quarantine_test_destroy=0;
    worker_test_set_input_quarantine(7,0,0);
    reset();
    /* Test-only synthetic IDs exercise the fixed table's capacity boundary;
     * production insertion is reached through correction_span_reply. */
    for(uint32_t id=1000;id<1000+HOST_SESSIONS;++id)
        worker_test_set_input_quarantine(id,1,1);
    for(uint32_t id=1000;id<1000+HOST_SESSIONS;++id)
        assert(input_is_quarantined(id));
    worker_test_set_input_quarantine(2000,1,1);
    assert(!input_is_quarantined(2000));
    for(uint32_t id=1000;id<1000+HOST_SESSIONS;++id) {
        worker_test_set_input_quarantine(id,0,0);
        set_notice_capability(id,0);
    }
    for(uint32_t id=1000;id<1000+HOST_SESSIONS;++id)
        assert(!input_is_quarantined(id));
    reset();
    /* A rejected KEY must never leave the electronic KEY transaction open. */
    unsigned char malformed_key_payload[12]={0,1,0,0,0,0,0,0,0,0,0,0};
    wire_message rejected_key={W_KEY,47,7,12,malformed_key_payload};
    assert(dispatch(&rejected_key)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST);
    assert(!session.ui.electronic_key_active);
    reset();
    unsigned char valid_key_payload[12]={0,0,0,1,0,0,0,0,0,0,0,0};
    rejected_key.data=valid_key_payload;
    refresh_poison_set(7);
    assert(dispatch(&rejected_key)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    assert(!session.ui.electronic_key_active);
    refresh_poison_clear(7);
    reset();
    quarantine_test_create=1;
    wire_message create={W_CREATE,900,51,0,NULL};
    refresh_poison_set(7);
    assert(dispatch(&create)==0);
    assert(refresh_poisoned(7));
    int create_done=0;
    for(unsigned i=0;i<count;i++) if(types[i]==W_DONE) {
        assert(sessions[i]==51&&codes[i]==0);
        create_done=1;
    }
    assert(create_done);
    refresh_poison_clear(7);
    quarantine_test_create=0;
    reset();
    assert(dispatch(&rejected_key)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    assert(!session.ui.electronic_key_active);
    reset();
    /* A cache request without a fresh correction KEY is a local state error,
     * not an unknown operation, and must not emit input side effects. */
    wire_message cache={26,50,7,4,schema};
    assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();
    unsigned char schema2_cache[4]={0,0,0,2};
    cache.data=schema2_cache;
    assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    reset();
    session.ui.electronic_key_granted=1;
    session.ui.electronic_key_active=0;
    unsigned char schema2_quarantine_capability[8]={0,0,0,2,0,0,0,1};
    cache.data=schema2_quarantine_capability;cache.length=8;
    assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    assert(!session.ui.electronic_key_granted);
    for(unsigned i=0;i<count;i++)
        assert(types[i]!=W_CURRENT_SPAN_CACHE_REPLY&&types[i]!=W_INPUT_QUARANTINED);
    reset();
    cache.data=schema2_cache;cache.length=4;
    unsigned char invalid_schema2_capability[8]={0,0,0,2,0,0,0,2};
    cache.data=invalid_schema2_capability;cache.length=sizeof invalid_schema2_capability;
    assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST);
    for(unsigned i=0;i<count;i++)
        assert(types[i]!=W_CURRENT_SPAN_CACHE_REPLY&&types[i]!=W_INPUT_QUARANTINED);
    reset();cache.data=schema2_cache;cache.length=4;
    unsigned char bad_cache_schema[4]={0,0,0,3};
    cache.data=bad_cache_schema;
    assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST);
    reset();
    cache.data=schema; gui_role[0]=ROLE_PROPERTYAUX;
    assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    reset(); gui_role[0]=ROLE_NORMAL;
    /* A fresh KEY can authorize exactly one cache-only response. */
    simulate_cache_key=1;
    unsigned char key_payload[12]={0,0,0,1,0,0,0,0,0,0,0,0};
    wire_message key={W_KEY,49,7,12,key_payload};
    assert(dispatch(&key)==0);
    assert(session.ui.electronic_key_granted);
    wire_message other_session_state={W_STATE,53,8,0,NULL};
    reset();assert(dispatch(&other_session_state)==0);
    assert(!session.ui.electronic_key_granted);
    key.request=54;reset();assert(dispatch(&key)==0);
    assert(session.ui.electronic_key_granted);
    /* Read-only same-session requests do not steal the one-shot grant. */
    wire_message explain={W_QUERY_EXPLAIN,50,7,4,schema};
    reset();assert(dispatch(&explain)==0);
    assert(session.ui.electronic_key_granted);
    wire_message read_detail={W_GET_DETAIL,51,7,4,schema};
    reset();assert(dispatch(&read_detail)==0);
    assert(session.ui.electronic_key_granted);
    wire_message state={W_STATE,52,7,0,NULL};
    reset();assert(dispatch(&state)==0);
    assert(session.ui.electronic_key_granted);
    reset();
    cache.request=48;
    assert(dispatch(&cache)==0);
    assert(last_payload_type==W_CURRENT_SPAN_CACHE_REPLY);
    /* The existing dictionary resource path must supply BASE for a correction
     * span too, even when this synthetic body has no additional assets. */
    size_t off=4;
    for(int field=0;field<4;++field) {
        if(field==1) { assert(off+4<=last_payload_length&&wire_u32(last_payload+off)==1);off+=4; }
        assert(off+4<=last_payload_length);
        uint32_t units=wire_u32(last_payload+off);off+=4;
        assert(units<=(last_payload_length-off)/2);off+=2*units;
    }
    assert(off+4<=last_payload_length&&wire_u32(last_payload+off)>=1);
    assert(!session.ui.electronic_key_granted);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();
    assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    key.request=55;
    reset();assert(dispatch(&key)==0);
    assert(session.ui.electronic_key_granted);
    cache.data=bad_cache_schema;
    reset();assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST);
    assert(!session.ui.electronic_key_granted);
    cache.data=schema;
    reset();assert(dispatch(&cache)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    simulate_cache_key=0;
    reset();
    session.ui.focused=session.ui.visible=session.ui.homonym_visible=1;
    session.ui.page_count=session.ui.page_ordinal=1;session.ui.total=session.ui.ordinal=1;
    session.ui.page_start=0;session.ui.candidates[0]=(atok_text){word,1};
    session.ui.preedit=(atok_text){0};session.ui.preedit_feedback=NULL;
    session.ui.electronic_count=0;session.ui.electronic_selected=-1;
    session.ui.electronic_names[0]=(atok_text){0};session.ui.electronic_paths[0]=(atok_text){0};
    session.ui.electronic_heading=(atok_text){0};session.ui.electronic_body=(atok_text){0};
    session.ui.electronic_lookup_prefix=(atok_text){0};
    request_id=51;
    wire_message m={W_GET_DETAIL,51,7,4,schema};
    assert(dispatch(&m)==0);
    assert(types[0]==W_DETAIL_REPLY&&requests[0]==51&&sessions[0]==7);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();m.length=0;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST);
    reset();m.length=4;schema[3]=2;assert(dispatch(&m)==0);
    assert(types[0]==W_DETAIL_REPLY&&requests[0]==51&&sessions[0]==7);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();schema[3]=3;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST);
    reset();schema[3]=1;gui_role[0]=ROLE_PROPERTYAUX;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    reset();gui_role[0]=ROLE_DICUT;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    reset();gui_role[0]=ROLE_NATIVE_PROPERTYAUX;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    reset();gui_role[0]=ROLE_NATIVE_DICUT;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    /* Narrow ensure: fixed schema 1 + expected selected ordinal, ordinary role
     * only, no COMMIT/FORWARD, and malformed/role/ordinal faults are no-ops. */
    gui_role[0]=ROLE_NORMAL;session.ui.focused=session.ui.visible=1;
    session.ui.total=session.ui.ordinal=session.ui.page_count=session.ui.page_ordinal=1;
    session.ui.page_start=0;
    unsigned char ensure_payload[8]={0,0,0,1,0,0,0,1};
    unsigned char bad_ensure[8]={0,0,0,2,0,0,0,1};
    ensure_calls=0;ensure_result=0;ensure_ordinal=0;
    reset();m=(wire_message){W_ENSURE_DETAIL,52,7,8,ensure_payload};
    assert(dispatch(&m)==0);
    assert(ensure_calls==1&&ensure_ordinal==1);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();m.data=bad_ensure;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST&&ensure_calls==1);
    reset();m.length=4;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST&&ensure_calls==1);
    reset();m.data=ensure_payload;m.length=8;
    ensure_payload[7]=0;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST&&ensure_calls==1);
    ensure_payload[7]=1;
    reset();ensure_result=-1;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE&&ensure_calls==2);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();gui_role[0]=ROLE_PROPERTYAUX;ensure_calls=0;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE&&ensure_calls==0);
    gui_role[0]=ROLE_NORMAL;
    ensure_result=0;
    for(ensure_fault=1;ensure_fault<=3;++ensure_fault) {
        reset();session.ui.ordinal=1;
        assert(dispatch(&m)==0);
        assert(types[0]==W_ERROR&&codes[0]==E_STATE);
        for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    }
    ensure_fault=0;
    reset();session.ui.ordinal=2;
    const int calls_before_stale=ensure_calls;
    assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE&&ensure_calls==calls_before_stale);
    /* Electronic collection is a distinct, narrow operation. A stale expected
     * ordinal must be rejected before any engine search or dictionary SET. */
    reset();m=(wire_message){19,53,7,8,ensure_payload};
    session.ui.ordinal=2;
    assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();m.type=20; // page availability has the same selection guard
    assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    /* The page-less operation is distinct from an invalid candidate ordinal.
       Reject raw/empty/page-bearing states before sending any native event. */
    reset();schema[3]=1;m=(wire_message){22,54,7,4,schema};
    gui_role[0]=ROLE_NORMAL;session.ui.visible=0;
    session.ui.total=session.ui.ordinal=session.ui.page_count=session.ui.page_ordinal=0;
    session.ui.page_start=0;
    const int before_span_calls=ensure_calls;
    assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE&&ensure_calls==before_span_calls);
    session.ui.preedit=(atok_text){word,1};
    uint32_t raw_feedback[]={2};session.ui.preedit_feedback=raw_feedback;
    reset();assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE&&ensure_calls==before_span_calls);
    reset();gui_role[0]=ROLE_NATIVE_PROPERTYAUX;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE&&ensure_calls==before_span_calls);
    gui_role[0]=ROLE_NORMAL;raw_feedback[0]=1;ensure_fault=4;ensure_result=0;
    reset();assert(dispatch(&m)==0);
    assert(types[0]==110 && ensure_calls>before_span_calls && ensure_ordinal==0);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    ensure_fault=5;
    reset();assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR); // Fresh, but addressed to a different current word.
    for(unsigned i=0;i<count;i++) assert(types[i]!=110&&types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    session.ui.preedit=(atok_text){0};session.ui.preedit_feedback=NULL;
    dictionary_scope_output_suppression();
    puts("PASS detail dispatch role, schema, correlation and no-input-effects");
    return 0;
}
