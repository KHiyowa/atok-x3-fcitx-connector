#define _GNU_SOURCE
#define main electronic_availability_worker_main
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

static host_session fixtures[2];
static int calls,bad_sequence;
static uint32_t flags[2];
host_session *host_slot(int index){return index>=0&&index<2?&fixtures[index]:NULL;}
uint32_t wire_u32(const unsigned char *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
void wire_put(unsigned char *p,uint32_t n){p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n){
    (void)fd;(void)req;assert(type==101&&sid>=7&&sid<=8&&n>=4);
    /* Schema 3 appends action_count after the per-candidate availability
       flags. These fixtures emit no actions, so the last flag is n-8. */
    assert(n>=8&&wire_u32((const unsigned char *)data+n-4)==0);
    flags[sid-7]=wire_u32((const unsigned char *)data+n-8);return 0;
}
int host_basic_dictionary_availability(uint32_t sid,uint32_t ordinal,uint32_t seq,IMAuxDrawCallbackStruct **reply){
    static int ints[7];static IMAuxDrawCallbackStruct aux;
    assert(ordinal==1&&seq);++calls;
    int values[]={7,0,(int)0x81301006u,(int)(seq+bad_sequence),1,0,sid==7};
    memcpy(ints,values,sizeof ints);
    aux=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,7,ints,0,NULL};
    *reply=&aux;return 0;
}
void host_aux_get_done(uint32_t sid){assert(sid==7||sid==8);}
int main(void){
    for(int i=0;i<2;i++){
        fixtures[i].id=7+i;atok_adapter_init(&fixtures[i].ui,output,&fixtures[i]);
        atok_adapter *a=&fixtures[i].ui;
        a->focused=a->visible=a->total=a->ordinal=a->page_count=a->page_ordinal=1;
        UTFCHAR *word=malloc(sizeof(*word));assert(word);*word='w';
        a->candidates[0]=(atok_text){word,1};gui_role[i]=ROLE_NORMAL;
    }
    peer=1;request_id=42;
    assert(query_availability(&fixtures[0],1)>=0&&calls==1);
    snapshot(&fixtures[0]);assert(flags[0]==2);
    // Identical candidates/preedit in another SC must never reuse this result.
    assert(query_availability(&fixtures[1],1)>=0&&calls==2);
    snapshot(&fixtures[1]);assert(flags[1]==0);
    snapshot(&fixtures[0]);assert(flags[0]==2);
    assert(query_availability(&fixtures[0],1)>=0&&calls==2); // heartbeat-style reuse
    fixtures[0].ui.candidates[0].data[0]='x';bad_sequence=1;
    assert(query_availability(&fixtures[0],1)<0&&calls==3);
    snapshot(&fixtures[0]);assert(flags[0]==0); // stale result cleared
    for(int i=0;i<2;i++)atok_adapter_destroy(&fixtures[i].ui);
    return 0;
}
