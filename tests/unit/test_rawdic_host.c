/* Cover the actual host AUX boundary, not just a worker's permissive mock. */
#define _GNU_SOURCE
#include "../../src/host/le_host.c"
#include <assert.h>
static int sent,cleaned;
static IMAuxDrawCallbackStruct response;
static void send_event(iml_session session,IMInputEvent *event)
{
    assert(session==&sessions[0].le&&event->type==IM_EventAuxGet);
    IMAuxDrawCallbackStruct *request=event->auxget.fromaux;
    assert(request&&request->aux_index==1);
    assert(!strcmp(request->aux_name,"jp.co.justsystem.atokx3.BasicAux"));
    assert((uint32_t)request->integer_values[2]==0x8c200011u);
    assert((request->count_integer_values==7||request->count_integer_values==11)&&
           request->count_string_values==1);
    if(request->count_integer_values==7)
        assert(request->integer_values[4]==1&&request->integer_values[5]==4&&
               request->integer_values[6]==0);
    ++sent;event->auxget.toaux=&response;
}
static void *cleanup(iml_session session){assert(session==&sessions[0].le);++cleaned;return NULL;}
int main(void)
{
    if_methods_t fake={0};fake.if_SendEvent=send_event;methods=&fake;callbacks.iml_delete=cleanup;
    host_session *s=&sessions[0];s->id=7;s->triggered=1;
    s->ui.focused=s->ui.visible=1;s->ui.total=s->ui.ordinal=s->ui.page_ordinal=s->ui.page_count=1;
    UTFCHAR path[]={'/','s','y','n','t','h'};
    IMText text={.encoding=UTF16_CODESET,.char_length=6,.text.utf_chars=path};
    int values[]={11,1,(int)0x8c200011u,42,3,4,0,1,10,3,123};
    IMAuxDrawCallbackStruct *reply=NULL;
    assert(host_aux_get(7,1,11,values,1,&text,&reply)==0&&reply==&response&&sent==1);
    host_aux_get_done(7);assert(cleaned==1);
    values[2]=(int)0x8c200012u;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);values[2]=(int)0x8c200011u;
    assert(host_aux_get(7,1,10,values,1,&text,&reply)<0);
    values[4]=4;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);values[4]=3;
    values[5]=9;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);values[5]=4;
    assert(host_aux_get(7,1,11,values,0,NULL,&reply)<0);
    assert(sent==1);
    /* Resource authorization is for the current candidate, not ordinal one.
       Exercise both an in-page selection and a selection on a later page. */
    s->ui.total=24;s->ui.page_count=9;
    s->ui.ordinal=s->ui.page_ordinal=3;
    assert(host_aux_get(7,1,11,values,1,&text,&reply)==0&&reply==&response&&sent==2);
    host_aux_get_done(7);assert(cleaned==2);
    s->ui.page_start=9;s->ui.page_ordinal=5;s->ui.ordinal=14;
    assert(host_aux_get(7,1,11,values,1,&text,&reply)==0&&reply==&response&&sent==3);
    host_aux_get_done(7);assert(cleaned==3);
    /* Fixing the ordinal must not weaken the focused, visible, valid-page
       checks or the narrow rawdic envelope admission. */
    s->ui.focused=0;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);s->ui.focused=1;
    s->ui.visible=0;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);s->ui.visible=1;
    s->ui.ordinal=13;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);s->ui.ordinal=14;
    s->ui.page_ordinal=10;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);s->ui.page_ordinal=5;
    s->ui.total=13;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);s->ui.total=24;
    values[2]=(int)0x8c200012u;assert(host_aux_get(7,1,11,values,1,&text,&reply)<0);
    assert(sent==3&&cleaned==3);

    /* The page-less correction span gets a separate path-bound scope. It
       requires BASE in the first batch and rejects a different session/path. */
    s->ui.visible=0;s->ui.total=s->ui.ordinal=s->ui.page_count=0;
    s->ui.page_ordinal=s->ui.page_start=0;
    UTFCHAR correction[]={'c','x'};uint32_t feedback[]={1,2};
    s->ui.preedit=(atok_text){correction,2};s->ui.preedit_feedback=feedback;
    s->ui.electronic_count=1;s->ui.electronic_selected=0;
    s->ui.electronic_raw_enabled[0]=1;s->ui.electronic_paths[0]=(atok_text){path,6};
    int base_values[]={7,1,(int)0x8c200011u,43,1,4,0};
    host_current_span_scope(7,1);host_current_span_resource_scope(7,&text,1);
    assert(host_aux_get(7,1,7,base_values,1,&text,&reply)==0&&sent==4);
    host_aux_get_done(7);assert(cleaned==4);
    int no_base[]={7,1,(int)0x8c200011u,44,1,1,3};
    assert(host_aux_get(7,1,7,no_base,1,&text,&reply)<0);
    UTFCHAR wrong_path[]={'/','o','t','h','e','r'};
    IMText wrong={.encoding=UTF16_CODESET,.char_length=6,.text.utf_chars=wrong_path};
    assert(host_aux_get(7,1,7,base_values,1,&wrong,&reply)<0);
    host_current_span_resource_scope(8,&text,1);
    assert(host_aux_get(7,1,7,base_values,1,&text,&reply)<0);
    host_current_span_resource_scope(7,NULL,0);host_current_span_scope(7,0);
    assert(sent==4&&cleaned==4);
    return 0;
}
