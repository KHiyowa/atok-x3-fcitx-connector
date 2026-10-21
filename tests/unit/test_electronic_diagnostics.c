/* Content-private metadata diagnostics: synthetic data, no product assets. */
#define _POSIX_C_SOURCE 200809L
#include "atok_adapter.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void exercise(int enabled)
{
    assert(setenv("ATOK_IPC_DIAG",enabled?"1":"0",1)==0);
    FILE *capture=tmpfile();assert(capture);
    int saved=dup(STDERR_FILENO);assert(saved>=0);
    assert(dup2(fileno(capture),STDERR_FILENO)>=0);
    UTFCHAR secret[]={'S','E','C','R','E','T'};
    IMText strings[5]={
        {.encoding=UTF16_CODESET},
        {.encoding=UTF16_CODESET},
        {.encoding=UTF16_CODESET,.char_length=6,.text.utf_chars=secret},
        {.encoding=UTF16_CODESET,.char_length=6,.text.utf_chars=secret},
        {.encoding=UTF16_CODESET}};
    int values[]={8,5,(int)0x8c100003u,0,2,0,1,0};
    IMAuxDrawCallbackStruct metadata={"jp.co.justsystem.atokx3.BasicAux",1,8,values,5,strings};
    atok_adapter a;atok_adapter_init(&a,0,0);
    assert(atok_adapter_instruction(&a,IMM_AUX_DRAW_2,&metadata)==1);
    assert(a.electronic_count==2&&!a.electronic_enabled[0]&&!a.electronic_enabled[1]);
    fflush(stderr);assert(dup2(saved,STDERR_FILENO)>=0);close(saved);
    rewind(capture);char log[4096]={0};size_t n=fread(log,1,sizeof(log)-1,capture);
    assert(!ferror(capture));fclose(capture);
    if(enabled) {
        assert(strstr(log,"electronic metadata slot=0 name_empty=1 path_empty=0 enabled=1 usable=0"));
        assert(strstr(log,"electronic metadata slot=1 name_empty=0 path_empty=1 enabled=0 usable=0"));
        assert(!strstr(log,"SECRET")&&!strstr(log,"BasicAux"));
    } else assert(n==0);
    atok_adapter_destroy(&a);
}
int main(void)
{
    exercise(0);exercise(1);exercise(0);
    assert(unsetenv("ATOK_IPC_DIAG")==0);
    return 0;
}
