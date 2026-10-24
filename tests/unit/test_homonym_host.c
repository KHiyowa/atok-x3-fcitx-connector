/* Regression for the actual fail-fast path; synthetic callbacks only. */
#define _GNU_SOURCE
#include "../../src/host/le_host.c"
#include <assert.h>

static int commits;
static void capture(void *user,atok_output_kind kind,const void *data)
{
    const IMText *text=data;
    assert(user==&sessions[0]&&kind==ATOK_COMMIT);
    assert(text->char_length==1&&text->text.utf_chars[0]=='A');++commits;
}
static iml_inst *instruction(unsigned op,const void *data,size_t n)
{
    iml_inst *p=calloc(1,sizeof(*p)+n);assert(p);p->opcode=op;
    memcpy(&p->operand,data,n);return p;
}
int main(void)
{
    host_session *s=&sessions[0];s->id=7;
    atok_adapter_init(&s->ui,capture,s);atok_adapter_focus(&s->ui,1);
    UTFCHAR word[]={'A'},note[]={'m'},other[]={'B'};
    IMText fields[6]={
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=word},
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=note},
        {.encoding=UTF16_CODESET},
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=other},
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=note},
        {.encoding=UTF16_CODESET}};
    int values[]={9,6,(int)0x88100003u,0,2,2,2,0x01960001,0x01960002};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,9,values,6,fields};
    iml_inst *head=instruction(IMM_AUX_DRAW_2,&aux,sizeof(aux));
    assert(iml_execute_iml_wrapper(&s->le,&head)==NULL);
    assert(s->ui.homonym_count==2);free(head);
    head=instruction(IMM_COMMIT,&fields[0],sizeof(fields[0]));
    assert(iml_execute_iml_wrapper(&s->le,&head)==NULL&&commits==1);
    free(head);atok_adapter_destroy(&s->ui);return 0;
}
