/* Exercise the production collector against synthetic, reordering LE callbacks. */
#define _GNU_SOURCE
#define main electronic_collection_worker_main
#include "../../src/worker/main.c"
#undef main
#include <assert.h>

static host_session fixture;
static unsigned char reply_data[2048];
static uint32_t reply_size;
static int fault, selected, calls;
static int ensure_calls;
host_session *host_slot(int index) { return index==0?&fixture:NULL; }
uint32_t wire_u32(const unsigned char *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n) {p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n) {
    (void)fd;assert(type==108&&req==42&&sid==7&&n<=sizeof(reply_data));
    memcpy(reply_data,data,n);reply_size=n;return 0;
}
static IMText txt(UTFCHAR *s,unsigned n) {
    IMText t={.encoding=UTF16_CODESET,.char_length=n};t.text.utf_chars=s;return t;
}
static void publish(void) {
    UTFCHAR word[]={'w'},empty[]={0},names[2][2]={{'A',0},{'B',0}},paths[2][2]={{'a',0},{'b',0}};
    IMText strings[5]={txt(empty,0),txt(names[selected],1),txt(paths[selected],1),
        txt(names[1-selected],1),txt(paths[1-selected],1)};
    int values[]={8,5,(int)0x8c100003u,0,2,0,1,1};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,8,values,5,strings};
    assert(atok_adapter_instruction(&fixture.ui,IMM_AUX_DRAW_2,&aux)==1);
    UTFCHAR body[]={'b','o','d','y',(UTFCHAR)('A'+selected)};
    IMText bodies[]={txt(word,1),txt(empty,0),txt(empty,0),txt(body,5)};
    int body_values[]={7,4,(int)0x8c100004u,0,0,-1,1};
    aux=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,7,body_values,4,bodies};
    assert(atok_adapter_instruction(&fixture.ui,IMM_AUX_DRAW_2,&aux)==1);
}
int host_basic_dictionary_prepare(uint32_t sid,uint32_t ordinal,uint32_t seq) {
    assert(sid==7&&ordinal==1&&seq);++calls;selected=0;publish();
    if(fault==1)output(&fixture,ATOK_COMMIT,NULL);
    if(fault==2)++fixture.ui.ordinal;
    return 0;
}
int host_basic_dictionary_select(uint32_t sid,uint32_t ordinal,uint32_t seq,int index,IMText *path) {
    assert(sid==7&&ordinal==1&&seq&&index==1&&path&&path->char_length==1);
    assert(path->text.utf_chars[0]==(selected?'a':'b'));
    ++calls;selected=1-selected;publish();return 0;
}
int host_basic_dictionary_availability(uint32_t sid,uint32_t ordinal,uint32_t seq,IMAuxDrawCallbackStruct **reply) {
    (void)sid;(void)ordinal;(void)seq;(void)reply;return -1;
}
int host_ensure_detail(uint32_t sid,uint32_t ordinal) {
    assert(sid==7&&ordinal==1);++ensure_calls;return 0;
}
static void expect_text(size_t *offset,const char *s) {
    size_t n=strlen(s);assert(wire_u32(reply_data+*offset)==n);*offset+=4;
    for(size_t i=0;i<n;i++){assert(reply_data[*offset]==0&&reply_data[*offset+1]==(unsigned char)s[i]);*offset+=2;}
}
int main(void) {
    fixture.id=7;atok_adapter_init(&fixture.ui,output,&fixture);
    fixture.ui.focused=fixture.ui.visible=1;
    fixture.ui.total=fixture.ui.ordinal=fixture.ui.page_count=fixture.ui.page_ordinal=1;
    UTFCHAR *word=malloc(sizeof(*word));assert(word);*word='w';
    fixture.ui.candidates[0]=(atok_text){word,1};
    peer=1;request_id=42;gui_role[0]=ROLE_NORMAL;
    assert(dictionary_reply(&fixture,1)==0&&calls==3&&selected==0&&ensure_calls==1);
    assert(wire_u32(reply_data)==1&&wire_u32(reply_data+4)==1);
    size_t offset=8;expect_text(&offset,"w");assert(wire_u32(reply_data+offset)==2);offset+=4;
    expect_text(&offset,"electronic:0");expect_text(&offset,"A");expect_text(&offset,"bodyA");
    expect_text(&offset,"electronic:1");expect_text(&offset,"B");expect_text(&offset,"bodyB");
    assert(offset==reply_size);
    for(fault=1;fault<=2;fault++) {
        reply_size=0;fixture.ui.ordinal=1;
        assert(dictionary_reply(&fixture,1)<0&&reply_size==0);
    }
    atok_adapter_destroy(&fixture.ui);
    return 0;
}
