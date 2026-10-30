/* Synthetic BasicAux window operations. No ATOK binaries or dictionary text. */
#include "atok_adapter.h"
#include <assert.h>

static int emit(atok_adapter *a,unsigned command) {
    int ints[]={4,0,(int)command,0};
    IMAuxDrawCallbackStruct draw={"jp.co.justsystem.atokx3.BasicAux",1,4,ints,0,0};
    return atok_adapter_instruction(a,IMM_AUX_DRAW_2,&draw);
}
int main(void) {
    atok_adapter a;atok_adapter_init(&a,0,0);
    assert(emit(&a,0x8c100002u)>=0);
    assert(atok_adapter_window_action_count(&a)==1);
    assert(atok_adapter_window_action_at(&a,0)->origin==3); /* callbacks during CREATE are not user keys */
    atok_adapter_focus(&a,1);
    atok_adapter_window_actions_begin(&a,1); /* user KEY transaction */
    assert(atok_adapter_window_action_count(&a)==0);
    UTFCHAR empty[]={0},name[]={'D'},path[]={'d','0'};
    IMText strings[3]={
        {.encoding=UTF16_CODESET,.char_length=0,.text.utf_chars=empty},
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=name},
        {.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=path}};
    int metadata_ints[]={7,3,(int)0x8c100003u,0,1,0,1};
    IMAuxDrawCallbackStruct metadata={"jp.co.justsystem.atokx3.BasicAux",1,7,metadata_ints,3,strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==1);
    assert(atok_adapter_electronic_count(&a)==1);
    assert(emit(&a,0x8c100001u)>=0);
    const atok_window_action *opened=atok_adapter_window_action_at(&a,0);
    assert(opened && opened->selected_dictionary_id.length==2 && opened->selected_dictionary_id.data[1]=='0');
    path[1]='1';assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==1);
    assert(opened->selected_dictionary_id.data[1]=='0'); /* owned boundary snapshot, not current scan metadata */
    assert(emit(&a,0x8c100005u)>=0);
    assert(emit(&a,0x8c100002u)>=0);
    assert(atok_adapter_electronic_count(&a)==0 && atok_adapter_electronic_body(&a)->length==0);
    assert(atok_adapter_window_action_count(&a)==3);
    for (unsigned i=0;i<3;++i) {
        const atok_window_action *w=atok_adapter_window_action_at(&a,i);
        assert(w && w->sequence && w->family==2 && w->kind==i+1 && w->origin==1);
        if (i) assert(w->sequence>atok_adapter_window_action_at(&a,i-1)->sequence);
    }
    const unsigned long long previous=atok_adapter_window_action_at(&a,2)->sequence;
    assert(!atok_adapter_window_action_at(&a,3));
    /* A new dispatch cannot expose a previous KEY's show as its own action. */
    atok_adapter_window_actions_begin(&a,2);
    assert(atok_adapter_window_action_count(&a)==0);
    assert(emit(&a,0x8c100001u)>=0);
    const atok_window_action *internal=atok_adapter_window_action_at(&a,0);
    assert(internal && internal->origin==2 && internal->sequence>previous);
    /* Homonym operations use their own family in the same bounded queue. */
    atok_adapter_window_actions_begin(&a,1);
    assert(emit(&a,0x88100001u)>=0);
    assert(a.homonym_visible==1); /* notification capture must preserve cache semantics */
    assert(emit(&a,0x88100002u)>=0);
    assert(a.homonym_visible==0);
    assert(atok_adapter_window_action_count(&a)==2);
    assert(atok_adapter_window_action_at(&a,0)->family==1);
    assert(atok_adapter_window_action_at(&a,0)->kind==1);
    assert(atok_adapter_window_action_at(&a,1)->kind==3);
    /* Malformed optional window callbacks must not terminate normal input. */
    atok_adapter_window_actions_begin(&a,1);
    int ints[]={5,0,(int)0x8c100005u,0,123};
    IMAuxDrawCallbackStruct bad={"jp.co.justsystem.atokx3.BasicAux",1,5,ints,0,0};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&bad)==0);
    assert(atok_adapter_window_action_count(&a)==0);
    atok_adapter_window_actions_begin(&a,1);
    ints[0]=4;ints[2]=(int)0x88100001u; /* mismatched envelope, homonym family */
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&bad)==0);
    assert(atok_adapter_window_action_count(&a)==0);
    ints[0]=3;bad.count_integer_values=3; /* recognizable but truncated optional control */
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&bad)==0);
    assert(atok_adapter_window_action_count(&a)==0);
    bad.count_integer_values=5;
    atok_adapter_window_actions_begin(&a,1);
    /* An oversized dispatch must not publish a plausible truncated prefix. */
    for(unsigned i=0;i<33;++i)assert(emit(&a,0x8c100005u)>=0);
    assert(atok_adapter_window_action_count(&a)==0);
    assert(a.focused==1);
    atok_adapter_window_actions_begin(&a,1);
    assert(emit(&a,0x8c100002u)>=0);
    assert(atok_adapter_window_action_count(&a)==1);
    atok_adapter_focus(&a,0);
    atok_adapter_destroy(&a);
    return 0;
}
