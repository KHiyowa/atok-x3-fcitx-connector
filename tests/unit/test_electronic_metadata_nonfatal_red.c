#define main electronic_metadata_existing_main
#include "test_electronic_empty_host.c"
#undef main

int main(int argc, char **argv)
{
    const int duplicate=argc>1 && strcmp(argv[1],"duplicate")==0;
    host_session *s=&sessions[0];
    s->id=7;
    atok_adapter_init(&s->ui,capture,s);
    atok_adapter_focus(&s->ui,1);
    UTFCHAR word[]={'w'},name[]={'D'},path0[]={'p'},path1[]={'q'};
    UTFCHAR distinct_paths[11][1];
    IMText fields[23]={0};
    int values[17]={0};
    const int count=duplicate?2:11;
    for(int i=0;i<23;++i) fields[i].encoding=UTF16_CODESET;
    for(int i=0;i<count;++i) {
        fields[1+2*i].char_length=1;
        fields[1+2*i].text.utf_chars=name;
        fields[2+2*i].char_length=1;
        fields[2+2*i].text.utf_chars=path0;
    }
    fields[4].text.utf_chars=path1;
    int valid_values[]={8,5,(int)0x8c100003u,0,2,0,1,1};
    IMAuxDrawCallbackStruct valid={
        "jp.co.justsystem.atokx3.BasicAux",1,8,valid_values,5,fields};
    iml_inst *head=instruction(IMM_AUX_DRAW_2|IMM_CB_RESULT_REQUIRED,
                              &valid,sizeof(valid));
    assert(iml_execute_iml_wrapper(&s->le,&head)==NULL);
    free(head);
    assert(atok_adapter_electronic_count(&s->ui)==2);
    fields[4].text.utf_chars=path0;
    if(!duplicate) {
        for(int i=0;i<count;++i) {
            distinct_paths[i][0]=(UTFCHAR)('a'+i);
            fields[2+2*i].text.utf_chars=distinct_paths[i];
        }
    }
    values[0]=6+count;
    values[1]=1+2*count;
    values[2]=(int)0x8c100003u;
    values[4]=count;
    for(int i=0;i<count;++i) values[6+i]=1;
    IMAuxDrawCallbackStruct invalid={
        "jp.co.justsystem.atokx3.BasicAux",1,6+count,values,1+2*count,fields};
    IMText commit={
        .encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=word};
    head=instruction(IMM_AUX_DRAW_2|IMM_CB_RESULT_REQUIRED,
                     &invalid,sizeof(invalid));
    head->next=instruction(IMM_COMMIT,&commit,sizeof(commit));
    assert(iml_execute_iml_wrapper(&s->le,&head)==NULL);
    assert(commits==1 && s->ui.focused);
    assert(atok_adapter_electronic_count(&s->ui)==0);
    assert(s->ui.electronic_selected==-1);
    assert(s->ui.electronic_body.length==0);
    free(head->next);
    free(head);
    atok_adapter_destroy(&s->ui);
    return 0;
}
