/* Synthetic readonly export fixture. No LE calls, profile, or product data. */
#define _GNU_SOURCE
#define main detail_worker_entry
#include "../../src/worker/main.c"
#undef main
#include <assert.h>

static unsigned char captured[1024];
static uint32_t captured_size;
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n)
{ p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd; assert(type==107 && req==33 && sid==7 && n<=sizeof(captured));
    memcpy(captured,data,n); captured_size=n; return 0;
}
static void expect_none(host_session *s)
{
    captured_size=0; assert(detail_reply(s)==0);
    assert(captured_size==24);
    assert(wire_u32(captured)==1 && wire_u32(captured+4)==0);
    for(unsigned i=8;i<24;i+=4) assert(wire_u32(captured+i)==0);
}
int main(void)
{
    host_session s={0};s.id=7;
    UTFCHAR word[]={'w'}, note[]={'<','x','>','\n','e'};
    atok_adapter *a=&s.ui;
    a->focused=1;a->visible=1;a->homonym_visible=1;
    a->page_count=1;a->total=2;a->ordinal=2;a->page_ordinal=1;a->page_start=1;
    a->candidates[0]=(atok_text){word,1};
    a->homonym_count=1;a->homonym_words[0]=(atok_text){word,1};
    a->homonym_notes[0]=(atok_text){note,5};
    peer=1;request_id=33;
    assert(detail_reply(&s)==0);
    assert(captured_size==36);
    assert(wire_u32(captured)==1 && wire_u32(captured+4)==1 && wire_u32(captured+8)==2);
    assert(wire_u32(captured+12)==1 && captured[17]=='w');
    assert(wire_u32(captured+18)==0 && wire_u32(captured+22)==5);
    assert(captured[27]=='<' && captured[35]=='e');
    a->focused=0;expect_none(&s);a->focused=1;
    a->visible=0;expect_none(&s);a->visible=1;
    a->homonym_visible=0;expect_none(&s);a->homonym_visible=1;
    a->ordinal=1;expect_none(&s);a->ordinal=2; // wrong page
    a->homonym_count=0;expect_none(&s);a->homonym_count=1;
    UTFCHAR other[]={'q'};a->homonym_words[0]=(atok_text){other,1};expect_none(&s);
    a->homonym_words[0]=(atok_text){word,1};
    a->homonym_notes[0]=(atok_text){NULL,0};expect_none(&s);
    // Do not turn ordinary page comments into a homonym explanation.
    a->comments[0]=(atok_text){note,5};expect_none(&s);
    puts("PASS readonly selected homonym detail export");
    return 0;
}
