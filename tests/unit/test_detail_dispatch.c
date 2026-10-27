#define _GNU_SOURCE
#define main detail_dispatch_entry
#include "../../src/worker/main.c"
#undef main
#include <assert.h>

static host_session session;
static uint32_t types[16], requests[16], sessions[16], codes[16];
static unsigned count;
host_session *host_find(uint32_t id) { return id==7 ? &session : NULL; }
host_session *host_slot(int index) { return index==0 ? &session : NULL; }
int host_open(const char *m,atok_output_fn o) { (void)m;(void)o;return 0; }
int host_create(uint32_t id) { (void)id;return -1; }
int host_destroy(uint32_t id) { (void)id;return -1; }
int host_focus(uint32_t id,int f) { (void)id;(void)f;return -1; }
int host_key(uint32_t id,int c,int ch,int m) { (void)id;(void)c;(void)ch;(void)m;return -1; }
int host_lookup(uint32_t id,int a,int o) { (void)id;(void)a;(void)o;return -1; }
#ifndef ATOK_PREDICTION_DISPATCH_FIXTURE
int host_prediction_select(uint32_t id, uint32_t event) { (void)id;(void)event; return -1; }
#endif
static int ensure_calls, ensure_result=0, ensure_ordinal, ensure_fault;
void host_current_span_scope(uint32_t id,int active)
{ assert(id==7);assert(active==0||active==1); }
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
    if ((ensure_fault!=4&&ensure_fault!=5)||id!=7||i!=1||ns!=1||!t||!r||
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
static unsigned char last_payload[8192];
static unsigned last_payload_len;
/* The prediction reply and the emitted commit are not the final wire message
   (SNAPSHOT and DONE follow them), so they are captured separately by type. */
static unsigned char pred_reply_payload[262144];
static unsigned pred_reply_len;
static unsigned char commit_payload[262144];
static unsigned commit_len;
const unsigned char *last_reply_payload() { return last_payload; }
unsigned last_reply_payload_len() { return last_payload_len; }
unsigned const char *pred_reply_payload_get() { return pred_reply_payload; }
unsigned pred_reply_payload_len() { return pred_reply_len; }
unsigned const char *commit_payload_get() { return commit_payload; }
unsigned commit_payload_len() { return commit_len; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd; assert(count<16); types[count]=type;requests[count]=req;sessions[count]=sid;
    codes[count]=data&&n==4?wire_u32(data):0;
    if(data&&n>0&&n<=sizeof(last_payload)) { memcpy(last_payload,data,n); last_payload_len=n; }
    else last_payload_len=0;
    if(type==112&&data&&n>0&&n<=sizeof(pred_reply_payload)) { memcpy(pred_reply_payload,data,n); pred_reply_len=n; }
    if(type==W_COMMIT&&data&&n>0&&n<=sizeof(commit_payload)) { memcpy(commit_payload,data,n); commit_len=n; }
    count++;return 0;
}
static void reset(void) { count=0; last_payload_len=0; pred_reply_len=0; commit_len=0; }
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
    peer=1;request_id=51;gui_role[0]=ROLE_NORMAL;
    unsigned char schema[4]={0,0,0,1};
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
    puts("PASS detail dispatch role, schema, correlation and no-input-effects");
    return 0;
}
