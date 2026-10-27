/* Reuse all real worker dispatch helpers and the established host fixture.
   Covers the schema-2 byway prediction: bounded reply, cursor, multi-candidate
   index -> event mapping, revision/single-consumption/snapshot gate failures,
   and the strict "exactly one genuine byte-equal LE commit" success check. */
#define _GNU_SOURCE
#include <string.h>
#define ATOK_DETAIL_DISPATCH_MAIN prediction_existing_dispatch_main
#define ATOK_PREDICTION_DISPATCH_FIXTURE
#include "test_detail_dispatch.c"

/* The fixture compiles the entire worker (src/worker/main.c) into this
   translation unit; the helpers below exist only in this test, so they use
   real names that the worker does not define. text() builds a UTF-16 IMText,
   message() feeds the adapter the raw SetData/Show ABI objects. */
static IMText text(UTFCHAR *s, unsigned n)
{
    IMText t={0}; t.encoding=UTF16_CODESET; t.text.utf_chars=s; t.char_length=n; return t;
}
static int message(atok_adapter *a, int *v, unsigned ni, IMText *s, unsigned ns)
{
    IMAuxDrawCallbackStruct d={"jp.co.justsystem.atokx3.BasicAux",1,(int)ni,v,(int)ns,s};
    return atok_adapter_instruction(a,IMM_AUX_DRAW_2,&d);
}
static int select_calls, output_mode, last_event, le_rc;
/* Distinct one-unit candidates: candidate i is 0x41+i. output_mode 0 is the
   single genuine byte-equal commit (success); 1..5 each emit a broken LE
   output so the worker's "exactly one byte-equal commit" check must fail. */
static UTFCHAR cand_unit[8];
int host_prediction_select(uint32_t id, uint32_t event)
{
    assert(id==7); ++select_calls; last_event=(int)event;
    if(le_rc) return le_rc;
    if(event<1||event>8) return -1;
    UTFCHAR one=cand_unit[event-1];
    UTFCHAR two[2]={one,one}; UTFCHAR other={0x5a};
    IMText good={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=&one};
    IMText longtext={.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=two};
    IMText wrongtext={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=&other};
    IMKeyEventStruct key={0};
    if(output_mode==0) output(&session,ATOK_COMMIT,&good);
    else if(output_mode==2) output(&session,ATOK_COMMIT,&longtext);
    else if(output_mode==3) output(&session,ATOK_COMMIT,&wrongtext);
    else if(output_mode==4) { output(&session,ATOK_COMMIT,&good); output(&session,ATOK_COMMIT,&good); }
    else if(output_mode==5) output(&session,ATOK_FORWARD_KEY,&key);
    /* output_mode 1: no commit at all. */
    return 0;
}
/* Build `cand` distinct candidates, two labels, cursor and has-correct raw
   bits, and show them. s1_state: 0 = present label, 1 = absent zeroed slot
   (proofreading-correction variant), 2 = present but empty label. */
static void setdata2(int cand,int cursor,int correct,int s1_state)
{
    IMText s[10]={{0}}; static UTFCHAR l0='L', l1='C', empty=0;
    for(int i=0;i<cand;i++) {
        cand_unit[i]=(UTFCHAR)(0x41+i);
        s[2+i]=text(&cand_unit[i],1);
    }
    s[0]=text(&l0,1);
    if(s1_state==0) s[1]=text(&l1,1);
    else if(s1_state==2) s[1]=text(&empty,0);
    /* s1_state==1 leaves the zeroed IMText: an absent slot, not an empty label. */
    int v[15]={0};
    v[0]=15; v[1]=2+cand; v[2]=(int)0x8a100003u; v[4]=0; v[5]=cand; v[6]=cursor; v[7]=correct;
    assert(message(&session.ui,v,15,s,2+cand)==1);
    int show[]={5,0,(int)0x8a100001u,0,0};
    assert(message(&session.ui,show,5,NULL,0)==1);
}
static void raw_session(void)
{
    atok_adapter_clear_prediction(&session.ui);
    static UTFCHAR word[]={'a'};
    session=(host_session){0}; session.id=7; session.ui.focused=1;
    session.ui.preedit=(atok_text){word,1};
    static uint32_t feedback[]={2};
    session.ui.preedit_feedback=feedback; session.ui.caret=1;
    gui_role[0]=ROLE_NORMAL; peer=1; request_id=91;
}
static void ready2(void) { raw_session(); setdata2(2,0,0,0); }
/* Verify a captured schema-2 PREDICTION_REPLY. Each text is a NUL-terminated
   UTFCHAR array; NULL means the field must be empty. Wire text units are
   big-endian like every other u32/text field. */
static int read_field(const unsigned char *p,unsigned n,unsigned *off,const UTFCHAR *field)
{
    if(*off+4>n) return 0;
    int u=(int)wire_u32(p+*off); *off+=4;
    if(u<0||*off+2u*(unsigned)u>n) return 0;
    if(!field) { return u==0; }
    for(int i=0;i<u;i++){
        unsigned g=((unsigned)p[*off]<<8)|((unsigned)p[*off+1]); *off+=2;
        if(g!=(unsigned)field[i]) return 0;
    }
    return 1;
}
static int verify_reply(uint64_t rev,int vis,int cnt,int cur,int corr,unsigned labels,
    const UTFCHAR *l0,const UTFCHAR *l1,const UTFCHAR *const *cands)
{
    const unsigned char *p=pred_reply_payload_get();
    unsigned n=pred_reply_payload_len();
    if(!p||n<32) return 0;
    if(wire_u32(p)!=2||wire_u32(p+4)!=(uint32_t)(rev>>32)||
       wire_u32(p+8)!=(uint32_t)rev||wire_u32(p+12)!=(uint32_t)vis) return 0;
    if(wire_u32(p+16)!=(uint32_t)cnt||(int)wire_u32(p+20)!=cur||wire_u32(p+24)!=(uint32_t)corr) return 0;
    if(wire_u32(p+28)!=labels) return 0;
    unsigned off=32;
    if(!read_field(p,n,&off,l0)) return 0;
    if(!read_field(p,n,&off,l1)) return 0;
    for(int i=0;i<cnt;i++) if(!read_field(p,n,&off,cands[i])) return 0;
    return off==n;
}
static void q(void) { unsigned char p[]={0,0,0,1}; wire_message m={23,91,7,4,p}; reset(); dispatch(&m); }
/* W_ERROR payload is the E_* code, not a wire type: has_reply(t) finds a
   reply type; err_has(code) finds a W_ERROR carrying that E_* code. */
static int has_reply(uint32_t t){ for(unsigned i=0;i<count;i++) if(types[i]==t) return 1; return 0; }
static int err_has(uint32_t code){ for(unsigned i=0;i<count;i++) if(types[i]==W_ERROR&&codes[i]==code) return 1; return 0; }
/* Pointers to the current distinct one-unit candidates (candidate i = 0x41+i). */
static const UTFCHAR **cand_units(void)
{
    static const UTFCHAR *ptrs[8];
    for(int i=0;i<8;i++) ptrs[i]=&cand_unit[i];
    return ptrs;
}
static uint64_t adv_rev(void)
{
    const unsigned char *p=pred_reply_payload_get();
    return ((uint64_t)wire_u32(p+4)<<32)|wire_u32(p+8);
}
static void fill_select(unsigned char *sp,uint64_t rev,int idx)
{
    memset(sp,0,16);
    wire_put(sp,2);
    wire_put(sp+4,(uint32_t)(rev>>32));
    wire_put(sp+8,(uint32_t)rev);
    wire_put(sp+12,(uint32_t)idx);
}
int main(void)
{
    static const UTFCHAR L[]={'L',0}, C[]={'C',0};
    /* ---- QUERY reply shape (schema 2) ---- */
    ready2(); q();
    assert(count>=1 && has_reply(W_PREDICTION_REPLY) && pred_reply_payload_len()>0);
    assert(verify_reply(session.ui.prediction_revision,1,2,0,0,3,L,C,cand_units()));
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT && types[i]!=W_FORWARD);
    /* Visible cursor/hasCorrect variants pass through raw. */
    ready2(); setdata2(2,1,1,0); q();
    assert(verify_reply(session.ui.prediction_revision,1,2,1,1,3,L,C,cand_units()));
    /* Single candidate with an absent s1 (proofreading-correction variant):
       labelFlags bit1 stays clear while both slots are still on the wire. */
    ready2(); setdata2(1,0,0,1); q();
    {
        static const UTFCHAR A[]={'A',0};
        const UTFCHAR *one[1]={A};
        assert(verify_reply(session.ui.prediction_revision,1,1,0,0,1,L,NULL,one));
    }
    /* Present but empty s1 is distinct: the pair (labelFlags=3, empty text)
       must not be collapsed into the absent form. */
    ready2(); setdata2(1,0,0,2); q();
    {
        static const UTFCHAR A[]={'A',0};
        const UTFCHAR *one[1]={A};
        assert(verify_reply(session.ui.prediction_revision,1,1,0,0,3,L,NULL,one));
    }
    /* Boundary: 8 candidates, cursor==count valid. */
    ready2(); setdata2(8,8,0,0); q();
    assert(verify_reply(session.ui.prediction_revision,1,8,8,0,3,L,C,cand_units()));
    /* Over-limit count (broken adapter >8) hides rather than partially display. */
    ready2(); session.ui.prediction_count=9; q();
    assert(verify_reply(0,0,0,0,0,0,NULL,NULL,NULL));
    /* Hidden reply is all-zero with count 0. */
    raw_session(); q();
    assert(verify_reply(0,0,0,0,0,0,NULL,NULL,NULL));
    /* QUERY schema/length guards -> E_REQUEST, no reply. */
    ready2();
    {
        unsigned char bad[]={0,0,0,2}; wire_message m2={23,91,7,4,bad};
        reset(); assert(dispatch(&m2)==0 && err_has(E_REQUEST)&&!has_reply(W_PREDICTION_REPLY)&&pred_reply_payload_len()==0);
        unsigned char bad0[]={0,0,0,0}; wire_message m0={23,91,7,4,bad0};
        reset(); assert(dispatch(&m0)==0 && err_has(E_REQUEST)&&!has_reply(W_PREDICTION_REPLY));
        wire_message mshort={23,91,7,4,bad}; mshort.length=2;
        reset(); assert(dispatch(&mshort)==0 && err_has(E_REQUEST)&&pred_reply_payload_len()==0);
    }
    /* ---- SELECT (24) schema 2: schema=2, revHi, revLo, index ---- */
    unsigned char sp[16];
    wire_message select={24,92,7,16,sp};
    ready2(); q();
    uint64_t rev=adv_rev();
    /* Index 0 -> event 1, single genuine byte-equal commit for candidate 0. */
    fill_select(sp,rev,0);
    request_id=92; select_calls=0; output_mode=0; le_rc=0; reset();
    assert(dispatch(&select)==0);
    assert(select_calls==1 && last_event==1 && has_reply(W_COMMIT)&&!has_reply(W_FORWARD));
    assert(commit_payload_len()==6 && commit_payload_get()[0]==0 &&
           commit_payload_get()[1]==0 && commit_payload_get()[2]==0 &&
           commit_payload_get()[3]==1 && commit_payload_get()[4]==0 &&
           commit_payload_get()[5]==0x41);
    /* Duplicate select: already consumed and not re-advertised -> E_STATE,
       the single-consumption gate fires before any LE call. */
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    /* Stale revision -> E_STATE (state gate), no LE call. */
    ready2(); q(); fill_select(sp,adv_rev()+1,0);
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    /* Schema 1 rejected (old FE) -> E_REQUEST, no silent fallback. */
    ready2(); q(); fill_select(sp,adv_rev(),0); sp[3]=1;
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_REQUEST)&&!has_reply(W_COMMIT));
    /* Wrong payload length -> E_REQUEST. */
    ready2(); q(); fill_select(sp,adv_rev(),0); select.length=8;
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_REQUEST));
    select.length=16;
    /* Stale (adapter revision moved on after advertise) -> E_STATE, no LE.
       SetData bumped ui.prediction_revision past the advertised revision. */
    ready2(); q(); fill_select(sp,adv_rev(),0); setdata2(2,0,0,0);
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    /* Caret changed: input snapshot hash differs -> E_STATE, no LE. */
    ready2(); q(); fill_select(sp,adv_rev(),0); session.ui.caret=2;
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    session.ui.caret=1;
    /* Feedback changed: input snapshot hash differs -> E_STATE, no LE. */
    ready2(); q(); fill_select(sp,adv_rev(),0); session.ui.preedit_feedback[0]=1;
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    session.ui.preedit_feedback[0]=2;
    /* Unfocused: not displayable and hash differs -> E_STATE, no LE. */
    ready2(); q(); fill_select(sp,adv_rev(),0); session.ui.focused=0;
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    session.ui.focused=1;
    /* Lookup visible: not displayable -> E_STATE, no LE. */
    ready2(); q(); fill_select(sp,adv_rev(),0); session.ui.visible=1;
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    session.ui.visible=0;
    /* Foreign role: dispatch ordinary_session gate -> E_STATE, no LE. */
    ready2(); q(); fill_select(sp,adv_rev(),0); gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    gui_role[0]=ROLE_NORMAL;
    /* LE returned -1 (engine error) -> E_ENGINE, no output. */
    ready2(); q(); fill_select(sp,adv_rev(),1); le_rc=-1;
    select_calls=0; reset();
    assert(dispatch(&select)==0 && select_calls==1 && err_has(E_ENGINE)&&!has_reply(W_COMMIT));
    le_rc=0;
    /* Output gate: the LE emitted no genuine single byte-equal commit.
       Mode 1 = no commit, 2 = wrong length, 3 = wrong content, 4 = doubled,
       5 = forwarded key instead of commit. */
    for(output_mode=1;output_mode<=5;++output_mode) {
        ready2(); q(); fill_select(sp,adv_rev(),1);
        select_calls=0; le_rc=0; reset();
        assert(dispatch(&select)==0 && select_calls==1 && last_event==2 &&
               err_has(E_ENGINE)&&!has_reply(W_COMMIT)&&!has_reply(W_FORWARD));
    }
    /* Index -> event mapping and byte-equal commit for every candidate. */
    for(int idx=0;idx<8;idx++) {
        ready2(); setdata2(8,0,0,0); q();
        fill_select(sp,adv_rev(),idx);
        select_calls=0; output_mode=0; le_rc=0; reset();
        assert(dispatch(&select)==0 && select_calls==1 && last_event==idx+1 && has_reply(W_COMMIT));
        assert(commit_payload_len()==6 && commit_payload_get()[5]==(0x41+idx));
    }
    /* Out-of-range index (==count) is rejected by the pre-LE index range check
       -> E_STATE, and the LE commit is candidate 1's (never index 2's). */
    ready2(); setdata2(2,0,0,0); q();
    fill_select(sp,adv_rev(),2);
    select_calls=0; output_mode=0; le_rc=0; reset();
    assert(dispatch(&select)==0 && select_calls==0 && err_has(E_STATE)&&!has_reply(W_COMMIT));
    puts("PASS prediction dispatch: schema2 reply, cursor, multi index, stale and duplicate refusal");
    return 0;
}
