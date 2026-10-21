/* Synthetic electronic-dictionary callbacks; no product text/assets. */
#include "atok_adapter.h"
#include <assert.h>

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
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&payload)==1);
    assert(atok_adapter_electronic_body(&a)->length==8);
    body[3]='X';
    assert(atok_adapter_electronic_body(&a)->data[3]=='B');
    body_ints[6]=2; // missing segment must be rejected
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&payload)==-1);
    ints[4]=11; // never silently clamp an oversized list
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==-1);
    int short_ints[]={4,0,(int)0x8c100003u,0};
    IMAuxDrawCallbackStruct short_metadata={"jp.co.justsystem.atokx3.BasicAux",1,4,short_ints,0,0};
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&short_metadata)==-1);
    short_ints[2]=(int)0x8c100004u;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&short_metadata)==-1);
    body_ints[6]=1;
    UTFCHAR broken[]={0xd800};
    body_strings[3].text.utf_chars=broken;body_strings[3].char_length=1;
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&payload)==-1);
    atok_adapter_focus(&a,0);
    assert(atok_adapter_electronic_count(&a)==0);
    assert(atok_adapter_electronic_body(&a)->length==0);
    atok_adapter_destroy(&a);
    return 0;
}
