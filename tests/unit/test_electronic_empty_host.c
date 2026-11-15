/* Regression for the reported production host fail-fast, not just the parser.
 * Synthetic callbacks only: no product LE, paths, or user store. */
#define _GNU_SOURCE
#include "../../src/host/le_host.c"
#include <assert.h>
#include <stddef.h>

static int commits;
static void capture(void *user, atok_output_kind kind, const void *data)
{
    assert(user==&sessions[0] && kind==ATOK_COMMIT);
    const IMText *text=data;
    assert(text->char_length==1 && text->text.utf_chars[0]=='w');
    ++commits;
}
static iml_inst *instruction(unsigned opcode,const void *data,size_t size)
{
    iml_inst *p=calloc(1,sizeof(*p)+size);
    assert(p);p->opcode=opcode;
    memcpy(&p->operand,data,size);
    return p;
}
int main(void)
{
    host_session *s=&sessions[0];s->id=7;
    atok_adapter_init(&s->ui,capture,s);
    atok_adapter_focus(&s->ui,1);
    UTFCHAR word[]={'w'},name[]={'D'},path[]={'p'},name2[]={'E'},path2[]={'q'};
    IMText fields[5]={
        {.encoding=UTF16_CODESET,.char_length=0},
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=name},
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=path},
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=name2},
        {.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=path2}};
    int values[]={8,5,(int)0x8c100003u,0,2,0,1,0};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,8,values,5,fields};
    IMText commit={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=word};
    // The failing report could not identify which field was empty. Cover all.
    for(int i=1;i<=4;i++) {
        fields[i].char_length=0;
        iml_inst *head=instruction(IMM_AUX_DRAW_2,&aux,sizeof(aux));
        head->next=instruction(IMM_COMMIT,&commit,sizeof(commit));
        assert(iml_execute_iml_wrapper(&s->le,&head)==NULL);
        assert(commits==i && s->ui.focused);
        free(head->next);free(head);fields[i].char_length=1;
    }
    /* A malformed recognized electronic-body notification is optional detail
       data: consume it, invalidate the body cache, and keep required callback
       handling from taking the complete LE host down. */
    int malformed_body[]={7,3,(int)0x8c100004u,0,0,0,0};
    IMAuxDrawCallbackStruct body={"jp.co.justsystem.atokx3.BasicAux",1,7,
                                  malformed_body,0,NULL};
    iml_inst *head=instruction(IMM_AUX_DRAW_2|IMM_CB_RESULT_REQUIRED,&body,sizeof(body));
    head->next=instruction(IMM_COMMIT,&commit,sizeof(commit));
    assert(iml_execute_iml_wrapper(&s->le,&head)==NULL);
    assert(commits==5&&s->ui.electronic_body.length==0);
    free(head->next);free(head);
    atok_adapter_destroy(&s->ui);
    puts("PASS malformed optional dictionary callbacks do not terminate host; commit survives");
    return 0;
}
