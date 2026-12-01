#define _GNU_SOURCE
#define main audio_worker_main
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

static size_t received;
static unsigned frames;
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n)
{ p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd;assert(type==111&&req==42&&sid==7&&n<=65536+256);
    const unsigned char *p=data;assert(wire_u32(p)==1);
    const uint32_t units=wire_u32(p+4);assert(units==12); // electronic:0
    size_t off=8+2*units;
    assert(wire_u32(p+off)==17);off+=4;
    assert(wire_u32(p+off)==17);off+=4;
    assert(wire_u32(p+off)==4u*1024u*1024u);off+=4;
    assert(wire_u32(p+off)==received);off+=4;
    const uint32_t bytes=wire_u32(p+off);off+=4;
    assert(bytes>0&&bytes<=65536&&off+bytes==n);
    for(uint32_t i=0;i<bytes;i++)assert(p[off+i]==(unsigned char)((received+i)%251));
    received+=bytes;++frames;return 0;
}
int main(void)
{
    request_id=42;
    unsigned char *data=malloc(4u*1024u*1024u+1);assert(data);
    for(size_t i=0;i<4u*1024u*1024u+1;i++)data[i]=(unsigned char)(i%251);
    assert(send_audio_chunks(7,"electronic:0",17,17,data,4u*1024u*1024u)==0);
    assert(received==4u*1024u*1024u&&frames==64);
    assert(send_audio_chunks(7,"electronic:0",17,17,data,4u*1024u*1024u+1)<0);
    assert(send_audio_chunks(7,"electronic:0",17,1,data,1)<0);
    assert(send_audio_chunks(7,"electronic:0",17,17,data,0)<0);
    assert(frames==64);free(data);
    puts("PASS bounded audio chunks; ordinary frame and image limits unchanged");
}
