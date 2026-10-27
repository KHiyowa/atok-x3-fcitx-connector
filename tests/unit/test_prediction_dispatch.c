/* Prediction dispatch security regression tests. */
#define ATOK_DETAIL_DISPATCH_MAIN prediction_existing_dispatch_main
#define ATOK_PREDICTION_DISPATCH_FIXTURE
#include "test_detail_dispatch.c"

static int select_calls, output_mode, last_id, last_selection;
static UTFCHAR candidates[8];
int host_prediction_select(uint32_t id,uint32_t selection)
{
    assert(id==7); ++select_calls; last_id=(int)id; last_selection=(int)selection;
    if(output_mode==5) return -1;
    if(output_mode==1) return 0;
    UTFCHAR other='Z';
    UTFCHAR pair[2]={candidates[selection-1],candidates[selection-1]};
    IMText good={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=&candidates[selection-1]};
    IMText long_text={.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=pair};
    IMText wrong={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=&other};
    IMKeyEventStruct key={0};
    if(output_mode==2) output(&session,ATOK_COMMIT,&long_text);
    else if(output_mode==3) output(&session,ATOK_COMMIT,&wrong);
    else if(output_mode==4) { output(&session,ATOK_COMMIT,&good); output(&session,ATOK_COMMIT,&good); }
    else if(output_mode==6) output(&session,ATOK_FORWARD_KEY,&key);
    else output(&session,ATOK_COMMIT,&good);
    return 0;
}
static void ready(int n)
{
    static UTFCHAR word[]={'a'}; static uint32_t feedback[]={2};
    for(int i=0;i<session.ui.prediction_count&&i<8;i++) free(session.ui.prediction_candidates[i].data);
    session=(host_session){0}; session.id=7; session.ui.focused=1;
    session.ui.preedit=(atok_text){word,1}; session.ui.preedit_feedback=feedback; session.ui.caret=1;
    session.ui.prediction_revision=42; session.ui.prediction_visible=1;
    session.ui.prediction_count=n; session.ui.prediction_cursor=0; session.ui.prediction_kind=1;
    for(int i=0;i<n;i++) { candidates[i]=(UTFCHAR)('A'+i); UTFCHAR *copy=malloc(sizeof(*copy)); assert(copy); *copy=candidates[i]; session.ui.prediction_candidates[i]=(atok_text){copy,1}; }
    gui_role[0]=ROLE_NORMAL; peer=1; request_id=91; reset();
}
static void query(void)
{
    unsigned char p[]={0,0,0,2}; wire_message q={23,91,7,4,p};
    reset(); assert(dispatch(&q)==0); assert(count>=1&&types[0]==W_PREDICTION_REPLY);
    /* Reply schema 2: fixed metadata is 28 bytes, candidate count and actual
       prediction kind/cursor must agree with the advertised adapter state. */
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
}
static int contains(uint32_t t){for(unsigned i=0;i<count;i++)if(types[i]==t)return 1;return 0;}
static uint32_t commit_payload_len(void){return last_commit_length;}
static const unsigned char *commit_payload_get(void){return last_commit;}
static void select_payload(unsigned char p[16],uint64_t rev,uint32_t index)
{ wire_put(p,2); wire_put(p+4,(uint32_t)(rev>>32)); wire_put(p+8,(uint32_t)rev); wire_put(p+12,index); }
int main(void)
{
    unsigned char p[16]; wire_message select={24,92,7,sizeof(p),p};
    /* Schema 1 is obsolete and must be rejected; worker uses schema 2,
       64-bit revision, and zero-based index. */
    ready(3); query(); wire_put(p,1); wire_put(p+4,0); wire_put(p+8,42); wire_put(p+12,0); reset();
    assert(dispatch(&select)==0&&select_calls==0&&contains(W_ERROR)&&!contains(W_COMMIT));
    ready(3); query(); select_payload(p,42,0); request_id=92; reset();
    assert(dispatch(&select)==0&&select_calls==1&&last_id==7&&last_selection==1&&contains(W_COMMIT));
    assert(commit_payload_len()==6&&commit_payload_get()[4]==0&&commit_payload_get()[5]=='A');
    reset(); assert(dispatch(&select)==0&&select_calls==1&&contains(W_ERROR)&&!contains(W_COMMIT));
    ready(3); query(); select_payload(p,43,0); reset();
    assert(dispatch(&select)==0&&select_calls==1&&contains(W_ERROR)&&!contains(W_COMMIT));
    /* Invalid candidate index is rejected before reaching the LE. */
    ready(3); query(); select_payload(p,42,3); reset();
    assert(dispatch(&select)==0&&select_calls==1&&contains(W_ERROR)&&!contains(W_COMMIT));
    /* Every candidate maps to its own one-based host selection and commit. */
    for(int i=0;i<3;i++) { ready(3); query(); select_payload(p,42,(uint32_t)i); reset();
        assert(dispatch(&select)==0&&last_selection==i+1&&contains(W_COMMIT));
        assert(commit_payload_len()==6&&commit_payload_get()[5]=='A'+i); }
    for(output_mode=1;output_mode<=6;output_mode++) {
        ready(3); query(); select_payload(p,42,1); reset();
        assert(dispatch(&select)==0&&contains(W_ERROR)&&!contains(W_COMMIT)&&!contains(W_FORWARD));
    }
    select.length=8; ready(3); query(); reset();
    assert(dispatch(&select)==0&&contains(W_ERROR));
    puts("PASS prediction dispatch: candidate-bound commit and selection guards");
    return 0;
}
