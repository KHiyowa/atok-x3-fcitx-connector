#include "atok_adapter.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static int commits;
static void output(void *user, atok_output_kind kind, const void *data)
{ (void)user; (void)data; if (kind==ATOK_COMMIT) ++commits; }
static IMText text(UTFCHAR *s, unsigned n)
{
    IMText t={0}; t.encoding=UTF16_CODESET; t.text.utf_chars=s; t.char_length=n; return t;
}
static int message(atok_adapter *a, int *v, unsigned ni, IMText *s, unsigned ns)
{
    IMAuxDrawCallbackStruct d={"jp.co.justsystem.atokx3.BasicAux",1,ni,v,ns,s};
    return atok_adapter_instruction(a,IMM_AUX_DRAW_2,&d);
}
static void compose(atok_adapter *a)
{
    UTFCHAR reading[]={0x304b,0x3093,0x3058};
    IMText t=text(reading,3);
    IMPreeditDrawCallbackStruct d={0}; d.text=&t; d.chg_length=a->preedit.length; d.caret=3;
    assert(atok_adapter_instruction(a,IMM_PREEDIT_DRAW,&d)==1);
}
static void single(atok_adapter *a)
{
    UTFCHAR label[]={'L'}, caption[]={'C'}, candidate[]={0x6f22,0x5b57};
    IMText s[]={text(label,1),text(caption,1),text(candidate,2)};
    int v[]={15,3,(int)0x8a100003u,0,0,1,0,0,60,158,-1,0,1000,0,0};
    assert(message(a,v,15,s,3)==1);
    candidate[0]='x';
    assert(a->prediction_count==1 && a->prediction_candidates[0].length==2 && a->prediction_candidates[0].data[0]==0x6f22);
    assert(a->prediction_label0_present==1 && a->prediction_label1_present==1);
    assert(a->prediction_label0.length==1 && a->prediction_label1.length==1);
    assert(!a->prediction_visible); /* SetData is not Show. */
    int show[]={5,0,(int)0x8a100001u,0,0};
    assert(message(a,show,5,NULL,0)==1 && a->prediction_visible);
}
static void historical_page(atok_adapter *a)
{
    a->visible=0; a->total=1; a->ordinal=1; a->page_count=1; a->page_ordinal=1; a->page_start=0;
    a->candidates[0].data=malloc(sizeof(UTFCHAR)); assert(a->candidates[0].data);
    a->candidates[0].data[0]=0x6f22; a->candidates[0].length=1;
}
static void decorated_reading(atok_adapter *a,unsigned mask)
{
    UTFCHAR reading[]={0x304b}; IMText t=text(reading,1);
    IMFeedback f={0}; f.type=IM_DECORATION_FEEDBACK; f.value=mask;
    IMFeedbackList list={0}; list.count_feedbacks=1; list.feedbacks=&f; t.feedback=&list;
    IMPreeditDrawCallbackStruct d={0}; d.text=&t; d.chg_length=a->preedit.length; d.caret=1;
    assert(atok_adapter_instruction(a,IMM_PREEDIT_DRAW,&d)==1);
}
int main(void)
{
    atok_adapter a,b; atok_adapter_init(&a,output,NULL); atok_adapter_init(&b,output,NULL);
    atok_adapter_focus(&a,1); atok_adapter_focus(&b,1); compose(&a); compose(&b);
    single(&a);
    assert(!b.prediction_visible && !b.prediction_count && !commits);
    uint64_t revision=a.prediction_revision;
    assert(revision);
    int unrelated[]={5,0,(int)0x8a100002u,0,4};
    assert(message(&a,unrelated,5,NULL,0)>=0 && a.prediction_visible);
    assert(a.prediction_revision==revision); /* ExplainTip hide is not byway hide. */
    int hide[]={5,0,(int)0x8a100002u,0,0};
    assert(message(&a,hide,5,NULL,0)==1 && !a.prediction_visible && !a.prediction_count);
    assert(a.prediction_revision!=revision);
    int show[]={5,0,(int)0x8a100001u,0,0};
    assert(message(&a,show,5,NULL,0)>=0 && !a.prediction_visible); /* No resurrection. */
    single(&a); atok_adapter_focus(&a,0);
    assert(!a.prediction_visible && !a.prediction_count);
    atok_adapter_focus(&a,1);
    assert(message(&a,show,5,NULL,0)>=0 && !a.prediction_visible);
    single(&a); compose(&a);
    assert(!a.prediction_visible && !a.prediction_count); /* Even equal preedit invalidates. */
    single(&a);
    assert(atok_adapter_instruction(&a,IMM_PREEDIT_DONE,NULL)==1 && !a.prediction_visible);
    compose(&a); single(&a);
    UTFCHAR result[]={'R'}; IMText committed=text(result,1);
    assert(atok_adapter_instruction(&a,IMM_COMMIT,&committed)==1 && commits==1);
    assert(!a.prediction_visible && !a.prediction_count);
    compose(&a); single(&a);
    atok_adapter_clear_prediction(&a);
    assert(!a.prediction_visible && !a.prediction_count);

    /* Optional malformed/unsupported byway never poisons ordinary input, and
       must revoke the previous candidate rather than leave it clickable. */
    UTFCHAR label[]={'L'}, candidate[]={'X'}, surrogate[]={0xd800}, nul[]={0};
    IMText s[]={text(label,1),text(label,1),text(candidate,1),text(candidate,1)};
    int v[]={15,3,(int)0x8a100003u,0,0,1,0,0,60,158,-1,0,1000,0,0};
    /* Synthetic multi-entry SetData uses the statically verified LE shape.
       The whole new set replaces the previous advertisement, and Show is
       still required before anything can be displayed. */
    single(&a); v[5]=2; v[1]=4; v[6]=1; v[7]=1;
    assert(message(&a,v,15,s,4)==1 && !a.prediction_visible);
    assert(a.prediction_count==2 && a.prediction_cursor==1 && a.prediction_has_correct==1);
    assert(a.prediction_candidates[0].length==1 && a.prediction_candidates[0].data[0]=='X');
    assert(a.prediction_candidates[1].length==1 && a.prediction_candidates[1].data[0]=='X');
    assert(message(&a,show,5,NULL,0)==1 && a.prediction_visible);
    /* A following SetData with a different single candidate replaces the set;
       successive pushes are never accumulated as one multi-candidate list. */
    v[5]=1; v[1]=3; v[6]=0; v[7]=0; candidate[0]='Y'; s[2]=text(candidate,1);
    assert(message(&a,v,15,s,3)==1 && a.prediction_count==1 &&
           a.prediction_candidates[0].data[0]=='Y');
    atok_adapter_clear_prediction(&a);
    candidate[0]='X'; s[2]=text(candidate,1);
    v[6]=0;
    /* Labels: an absent (zeroed) slot is distinct from a present empty label. */
    s[1]=(IMText){0};
    assert(message(&a,v,15,s,3)==1 && a.prediction_label0_present==1 &&
           a.prediction_label1_present==0 && a.prediction_label1.length==0);
    s[1]=text(label,0);
    assert(message(&a,v,15,s,3)==1 && a.prediction_label0_present==1 &&
           a.prediction_label1_present==1 && a.prediction_label1.length==0);
    /* Malformed labels never reach the cache or the wire: unpaired surrogate,
       NUL, non-UTF16, and over-limit all fail closed. */
    s[1]=text(surrogate,1);
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count &&
           !a.prediction_label0_present && !a.prediction_label1_present);
    s[1]=text(nul,1);
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count);
    s[1]=text(label,1); s[1].encoding=JAEUC_CODESET;
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count);
    s[1]=(IMText){.encoding=JAEUC_CODESET};
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count);
    s[1]=text(label,32769);
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count);
    s[0]=(IMText){0}; s[1]=text(label,1);
    assert(message(&a,v,15,s,3)==1 && a.prediction_label0_present==0 &&
           a.prediction_label1_present==1);
    s[0]=text(label,1);
    single(&a); s[2]=text(surrogate,1);
    assert(message(&a,v,15,s,3)==0 && !a.prediction_visible);
    s[2]=text(nul,1);
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count);
    s[2]=text(candidate,0);
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count);
    s[2]=text(candidate,32769);
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count);
    s[2]=text(candidate,1); single(&a); v[0]=14;
    assert(message(&a,v,15,s,3)==0 && !a.prediction_visible);
    v[0]=15; v[6]=2;
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count);
    v[6]=0; v[4]=1;
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count); /* AutoAbbrev not decoded as type0. */
    v[4]=0;
    atok_adapter_focus(&a,0);
    assert(message(&a,v,15,s,3)==0 && !a.prediction_count); /* Do not cache unfocused SetData. */
    atok_adapter_focus(&a,1);
    assert(message(&a,show,5,NULL,0)>=0 && !a.prediction_visible);
    single(&a);
    revision=a.prediction_revision;
    /* A zero-length ABI array need not have a NULL pointer. Never dereference
       it, but do not discard a valid Show just because storage is non-NULL. */
    assert(message(&a,show,5,s,0)==1 && a.prediction_visible);
    assert(a.prediction_revision==revision);
    assert(commits==1);
    atok_adapter c; atok_adapter_init(&c,output,NULL); atok_adapter_focus(&c,1);
    historical_page(&c);
    decorated_reading(&c,IMReverse);
    assert(c.total==1 && c.page_count==1 && c.candidates[0].length==1); /* Hidden converted detail survives. */
    decorated_reading(&c,IMUnderline);
    assert(!c.visible && !c.total && !c.ordinal && !c.page_count && !c.page_ordinal && !c.page_start);
    assert(!c.candidates[0].length); /* Old conversion page cannot block a new raw prediction. */
    historical_page(&c); c.visible=1;
    decorated_reading(&c,IMUnderline);
    assert(c.visible && c.total==1 && c.page_count==1); /* A live lookup wins. */
    c.visible=0;
    decorated_reading(&c,IMUnderline|IMReverse);
    assert(c.total==1 && c.page_count==1); /* Mixed decoration is not raw input. */
    atok_adapter_destroy(&c);
    atok_adapter_destroy(&a); atok_adapter_destroy(&b);
    puts("PASS prediction adapter: single byway, owned text, type isolation, lifecycle, fail-closed");
    return 0;
}
