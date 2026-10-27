/* Reuse all real worker dispatch helpers and the established host fixture. */
#define ATOK_DETAIL_DISPATCH_MAIN prediction_existing_dispatch_main
#define ATOK_PREDICTION_DISPATCH_FIXTURE
#include "test_detail_dispatch.c"

static int prediction_select_calls;
static int prediction_output_mode;
int host_prediction_select(uint32_t id)
{
    assert(id==7); ++prediction_select_calls;
    static UTFCHAR chosen[]={'X'};
    chosen[0]=prediction_output_mode==2?'Y':'X';
    IMText t={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=chosen};
    if(prediction_output_mode==4) {
        IMKeyEventStruct key={0}; output(&session,ATOK_FORWARD_KEY,&key);
    } else if(prediction_output_mode!=1) {
        output(&session,ATOK_COMMIT,&t);
        if(prediction_output_mode==3) output(&session,ATOK_COMMIT,&t);
    }
    return 0;
}
static void ready(void)
{
    static UTFCHAR word[]={'a'};
    static uint32_t feedback[]={2};
    atok_adapter_clear_prediction(&session.ui);
    session=(host_session){0}; session.id=7; session.ui.focused=1;
    session.ui.preedit=(atok_text){word,1}; session.ui.preedit_feedback=feedback; session.ui.caret=1;
    UTFCHAR *candidate=malloc(sizeof(*candidate)); assert(candidate); *candidate='X';
    session.ui.prediction_text=(atok_text){candidate,1};
    session.ui.prediction_revision=42; session.ui.prediction_visible=1;
    gui_role[0]=ROLE_NORMAL; peer=1; request_id=91; reset();
}
static void query(void)
{
    unsigned char p[]={0,0,0,1}; wire_message q={23,91,7,4,p};
    reset(); assert(dispatch(&q)==0);
    assert(count>=1 && types[0]==112 && sessions[0]==7 && requests[0]==91);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT && types[i]!=W_FORWARD);
}
static int contains(uint32_t t)
{ for(unsigned i=0;i<count;i++) if(types[i]==t) return 1; return 0; }
int main(void)
{
    unsigned char p[]={0,0,0,1,0,0,0,0,0,0,0,42};
    wire_message select={24,92,7,sizeof(p),p};
    ready(); query(); reset(); request_id=92;
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_COMMIT));
    reset(); assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    ready(); query(); ++session.ui.prediction_revision; reset();
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    ready(); query(); session.ui.caret=0; reset();
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    ready(); query(); session.ui.preedit_feedback[0]=1; reset();
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    session.ui.preedit_feedback[0]=2;
    ready(); query(); session.ui.focused=0; reset();
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    ready(); query(); session.ui.visible=1; reset();
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    ready(); query(); gui_role[0]=ROLE_NATIVE_PROPERTYAUX; reset();
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    ready(); reset(); /* Unadvertised candidates cannot be selected. */
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    ready(); query(); p[3]=2; reset();
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    p[3]=1; ready(); query(); select.length=8; reset();
    assert(dispatch(&select)==0 && prediction_select_calls==1 && contains(W_ERROR));
    select.length=sizeof(p);
    /* The native operation may only set a cursor when its key-list is absent.
       Success requires exactly one genuine COMMIT equal to the displayed
       candidate; mismatches/forwarding/duplicate output must never escape. */
    for(prediction_output_mode=1;prediction_output_mode<=4;++prediction_output_mode) {
        ready(); query(); reset();
        assert(dispatch(&select)==0 && contains(W_ERROR));
        assert(!contains(W_COMMIT) && !contains(W_FORWARD));
        assert(prediction_select_calls==1+prediction_output_mode);
        reset();
        assert(dispatch(&select)==0 && contains(W_ERROR));
        assert(prediction_select_calls==1+prediction_output_mode);
    }
    puts("PASS prediction dispatch: query-only observation, fixed select, stale and duplicate refusal");
    return 0;
}
