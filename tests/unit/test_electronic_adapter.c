/* Synthetic electronic-dictionary callbacks; no product text/assets. */
#include "atok_adapter.h"
#include <assert.h>
#include <stdlib.h>

int main(void)
{
    atok_adapter a;
    atok_adapter_init(&a,0,0);
    atok_adapter_focus(&a,1);
    UTFCHAR copyright[]={'c'},name0[]={'D','0'},name1[]={'D','1'};
    UTFCHAR path0[]={'/','d','0','.','d','r','t'},path1[]={'/','d','1','.','d','r','t'};
    IMText strings[5]={
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=copyright},
        {.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=name0},
        {.encoding=UTF16_CODESET,.char_length=7,.text.utf_chars=path0},
        {.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=name1},
        {.encoding=UTF16_CODESET,.char_length=7,.text.utf_chars=path1}};
    int ints[]={8,5,(int)0x8c100003u,0,2,0,1,1};
    IMAuxDrawCallbackStruct metadata={"jp.co.justsystem.atokx3.BasicAux",1,8,ints,5,strings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==1);
    assert(atok_adapter_electronic_count(&a)==2);
    const atok_text *title=atok_adapter_electronic_name(&a,1);
    assert(title && title->length==2 && title->data[1]=='1');
    // LE memory is borrowed only during the callback.
    name1[1]='X';path1[2]='X';
    assert(title->data[1]=='1');
    assert(atok_adapter_electronic_path(&a,1)->data[2]=='1');
    UTFCHAR heading[]={'w'},empty[]={0},body[]={'<','b','>','B','<','/','b','>'};
    IMText body_strings[4]={
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=heading},
        {.encoding=UTF16_CODESET,.char_length=0,.text.utf_chars=empty},
        {.encoding=UTF16_CODESET,.char_length=0,.text.utf_chars=empty},
        {.encoding=UTF16_CODESET,.char_length=8,.text.utf_chars=body}};
    int body_ints[]={7,4,(int)0x8c100004u,0,0,-1,1};
    IMAuxDrawCallbackStruct payload={"jp.co.justsystem.atokx3.BasicAux",1,7,body_ints,4,body_strings};
    /* A legitimate LE body notification may omit its lookup prefix.
     * Metadata and SHOW were observed in the same KEY transaction. */
    atok_adapter_key_transaction_begin(&a);
    a.window_action_origin=1;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==1);
    int show_ints[]={4,0,(int)0x8c100001u,0};
    IMAuxDrawCallbackStruct show={"jp.co.justsystem.atokx3.BasicAux",1,4,show_ints,0,NULL};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&show)==1);
    assert(a.electronic_key_observed==5);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&payload)==1);
    assert(a.electronic_key_observed==7);
    atok_adapter_key_transaction_finish(&a,1);
    assert(atok_adapter_current_span_cache_fresh(&a,0));
    assert(atok_adapter_electronic_body(&a)->length==8);
    body[3]='X';
    assert(atok_adapter_electronic_body(&a)->data[3]=='B');
    // Real desktop report: a well-shaped two-entry notification may contain
    // an empty name OR path. This optional data must not terminate the worker.
    // Preserve LE slot indices, but never select or display an incomplete slot.
    for (int field=1;field<=4;++field) {
        const unsigned saved=strings[field].char_length;
        strings[field].char_length=0;
        ints[5]=(field-1)/2; // incomplete slot may be selected by the LE
        const unsigned revision=a.electronic_metadata_revision;
        assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==1);
        assert(a.electronic_metadata_revision!=revision);
        assert(atok_adapter_electronic_count(&a)==2);
        assert(a.electronic_enabled[(field-1)/2]==0);
        assert(a.electronic_enabled[1-(field-1)/2]==1);
        assert(a.electronic_body.length==0); // old body cannot follow new metadata
        assert(a.focused==1);
        strings[field].char_length=saved;
    }
    ints[5]=0;
    for (int field=1;field<=4;++field) strings[field].char_length=0;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==1);
    assert(a.electronic_enabled[0]==0&&a.electronic_enabled[1]==0);
    strings[1].char_length=strings[3].char_length=2;
    strings[2].char_length=strings[4].char_length=7;
    body_ints[6]=2; // missing segment must be rejected
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&payload)==1);
    ints[4]=11; // never silently clamp an oversized list
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==-1);
    int short_ints[]={4,0,(int)0x8c100003u,0};
    IMAuxDrawCallbackStruct short_metadata={"jp.co.justsystem.atokx3.BasicAux",1,4,short_ints,0,0};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&short_metadata)==-1);
    short_ints[2]=(int)0x8c100004u;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&short_metadata)==1);
    body_ints[6]=1;
    UTFCHAR broken[]={0xd800};
    body_strings[3].text.utf_chars=broken;body_strings[3].char_length=1;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&payload)==1);
    ints[4]=2;ints[5]=0;
    // A display name is not identity: equal names with distinct paths are valid.
    UTFCHAR same[]={'S','a','m','e'},dpath0[]={'d','0'},dpath1[]={'d','1'};
    strings[1]=(IMText){.encoding=UTF16_CODESET,.char_length=4,.text.utf_chars=same};
    strings[2]=(IMText){.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=dpath0};
    strings[3]=(IMText){.encoding=UTF16_CODESET,.char_length=4,.text.utf_chars=same};
    strings[4]=(IMText){.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=dpath1};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==1);
    assert(atok_adapter_electronic_count(&a)==2);
    assert(a.electronic_enabled[0]==1&&a.electronic_enabled[1]==1);
    // A repeated non-empty path stays ambiguous after LE reordering: reject.
    strings[3]=(IMText){.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=name1};
    strings[4]=(IMText){.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=dpath0};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==-1);
    assert(atok_adapter_electronic_count(&a)==0);
    // Empty placeholders are not identities. The all-empty metadata earlier
    // already proves duplicate empty names/paths are not rejected.
    // The documented cap is ten complete entries, not eleven.
    UTFCHAR capnames[10][2],cappaths[10][2];
    IMText capstrings[21];int capints[16]={16,21,(int)0x8c100003u,0,10,0};
    capstrings[0]=(IMText){.encoding=UTF16_CODESET,.char_length=0,.text.utf_chars=copyright};
    for(int i=0;i<10;i++) {
        capnames[i][0]='N';capnames[i][1]=(UTFCHAR)('0'+i);
        cappaths[i][0]='p';cappaths[i][1]=(UTFCHAR)('0'+i);
        capstrings[1+2*i]=(IMText){.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=capnames[i]};
        capstrings[2+2*i]=(IMText){.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=cappaths[i]};
        capints[6+i]=1;
    }
    IMAuxDrawCallbackStruct capaux={"jp.co.justsystem.atokx3.BasicAux",1,16,capints,21,capstrings};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&capaux)==1);
    assert(atok_adapter_electronic_count(&a)==10);
    for(int i=0;i<10;i++) assert(a.electronic_enabled[i]==1);
    atok_adapter_focus(&a,0);
    assert(atok_adapter_electronic_count(&a)==0);
    assert(atok_adapter_electronic_body(&a)->length==0);
    /* The current-span grant is tied to one successful KEY and one cache
       revision, and can only be consumed once. */
    a.electronic_selected=0;
    atok_adapter_key_transaction_begin(&a);
    a.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&a,1);
    assert(atok_adapter_current_span_cache_fresh(&a,0));
    assert(atok_adapter_current_span_cache_fresh(&a,1));
    assert(!atok_adapter_current_span_cache_fresh(&a,0));
    atok_adapter_key_transaction_begin(&a);
    a.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&a,1);
    ++a.electronic_key_generation;
    assert(!atok_adapter_current_span_cache_fresh(&a,0));
    atok_adapter_key_transaction_begin(&a);
    a.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&a,1);
    ++a.electronic_body_revision;
    assert(!atok_adapter_current_span_cache_fresh(&a,0));
    /* Mutation and lifecycle callbacks inside the originating KEY revoke its
       grant even if later notifications in that same transaction look valid. */
    UTFCHAR inserted[]={'x'};
    a.preedit.data=calloc(2,sizeof(UTFCHAR));assert(a.preedit.data);
    a.preedit.data[0]='c';a.preedit.length=1;
    a.preedit_feedback=calloc(2,sizeof(uint32_t));
    assert(a.preedit_feedback);a.preedit_feedback[0]=1;
    IMText ins={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=inserted};
    IMPreeditDrawCallbackStruct draw={.caret=2,.chg_first=1,.chg_length=0,.text=&ins};
    atok_adapter_key_transaction_begin(&a);a.electronic_key_observed=7;
    assert(atok_adapter_instruction(&a,IMM_PREEDIT_DRAW,&draw)==1);
    a.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&a,1);
    assert(!atok_adapter_current_span_cache_fresh(&a,0));
    atok_adapter_key_transaction_begin(&a);a.electronic_key_observed=7;
    assert(atok_adapter_instruction(&a,IMM_PREEDIT_DONE,NULL)==1);
    a.electronic_key_observed=7;atok_adapter_key_transaction_finish(&a,1);
    assert(!atok_adapter_current_span_cache_fresh(&a,0));
    atok_adapter_key_transaction_begin(&a);a.electronic_key_observed=7;
    IMText committed={.encoding=UTF16_CODESET,.char_length=0,.text.utf_chars=NULL};
    assert(atok_adapter_instruction(&a,IMM_COMMIT,&committed)==1);
    a.electronic_key_observed=7;atok_adapter_key_transaction_finish(&a,1);
    assert(!atok_adapter_current_span_cache_fresh(&a,0));
    int hide_values[]={4,0,(int)0x8c100002u,0};
    IMAuxDrawCallbackStruct hide={"jp.co.justsystem.atokx3.BasicAux",1,4,
                                  hide_values,0,NULL};
    atok_adapter_key_transaction_begin(&a);a.electronic_key_observed=7;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&hide)==1);
    a.electronic_key_observed=7;atok_adapter_key_transaction_finish(&a,1);
    assert(!atok_adapter_current_span_cache_fresh(&a,0));
    atok_adapter_destroy(&a);
    return 0;
}
