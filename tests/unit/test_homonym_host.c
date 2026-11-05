/* Regression for the actual fail-fast path; synthetic callbacks only. */
#define _GNU_SOURCE
#include "../../src/host/le_host.c"
#include <assert.h>
#include <sys/wait.h>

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
    /* A real 10-plus-entry notification must not reach the fail-fast path.
       Over-limit is handled, the stale group is revoked, and ordinary input
       continues in the same worker transaction. */
    enum { OVER=ATOK_HOMONYM_MAX+1 };
    static int over_values[5+2*OVER];
    static IMText over_fields[OVER];
    static UTFCHAR over_word[]={'X'};
    over_values[0]=5+2*OVER;over_values[1]=OVER;over_values[2]=(int)0x88100003u;
    over_values[3]=0;over_values[4]=OVER;
    for(int i=0;i<OVER;++i) {
        over_values[5+i]=0;over_values[5+OVER+i]=(int)0x80010001u+i;
        over_fields[i]=(IMText){.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=over_word};
    }
    IMAuxDrawCallbackStruct over_aux={"jp.co.justsystem.atokx3.BasicAux",1,over_values[0],
                                     over_values,OVER,over_fields};
    head=instruction(IMM_AUX_DRAW_2,&over_aux,sizeof(over_aux));
    assert(iml_execute_iml_wrapper(&s->le,&head)==NULL);
    assert(!s->ui.homonym_count&&s->ui.homonym_suppressed);free(head);
    /* A recognized optional homonym notification with a broken internal
       envelope must revoke the cached detail but not terminate the worker.
       Frame/callback structure safety is distinct from the optional payload. */
    int malformed_values[]={5,1,(int)0x88100003u,0,2,1};
    IMAuxDrawCallbackStruct malformed={"jp.co.justsystem.atokx3.BasicAux",1,5,
                                       malformed_values,6,fields};
    head=instruction(IMM_AUX_DRAW_2,&malformed,sizeof(malformed));
    assert(iml_execute_iml_wrapper(&s->le,&head)==NULL);
    assert(!s->ui.homonym_count&&!s->ui.homonym_visible);
    free(head);
    /* IMM_CB_RESULT_REQUIRED must not be masked into an ignorable optional
       callback: the same malformed notification is fatal when LE requires a
       callback result. */
    pid_t child=fork();assert(child>=0);
    if(child==0) {
        head=instruction(IMM_AUX_DRAW_2|IMM_CB_RESULT_REQUIRED,&malformed,sizeof(malformed));
        (void)iml_execute_iml_wrapper(&s->le,&head);
        _Exit(0);
    }
    int status=0;assert(waitpid(child,&status,0)==child);
    assert(WIFEXITED(status)&&WEXITSTATUS(status)==9);
    head=instruction(IMM_COMMIT,&fields[0],sizeof(fields[0]));
    assert(iml_execute_iml_wrapper(&s->le,&head)==NULL&&commits==1);
    free(head);atok_adapter_destroy(&s->ui);return 0;
}
