#include "wire.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>
static void bad(const unsigned char *data,size_t n)
{
    int fd[2]; assert(socketpair(AF_UNIX,SOCK_STREAM,0,fd)==0);
    assert(write(fd[0],data,n)==(ssize_t)n);
    assert(shutdown(fd[0],SHUT_WR)==0);
    wire_message m;
    assert(wire_read(fd[1],&m)==-1); wire_free(&m);
    close(fd[0]); close(fd[1]);
}
int main(void)
{
    int fd[2]; assert(socketpair(AF_UNIX,SOCK_STREAM,0,fd)==0);
    unsigned char payload[8]; wire_put(payload,0x81001001); wire_put(payload+4,65535);
    assert(wire_u32(payload)==0x81001001);
    assert(wire_send(fd[0],W_LOOKUP,7,22,payload,8)==1);
    assert(wire_send(fd[0],W_STATE,8,22,NULL,0)==1);
    wire_message m;
    assert(wire_read(fd[1],&m)==1 && m.type==W_LOOKUP && m.request==7 && m.session==22);
    assert(m.length==8 && wire_u32(m.data+4)==65535); wire_free(&m);
    assert(wire_read(fd[1],&m)==1 && m.type==W_STATE && !m.length); wire_free(&m);
    assert(wire_send(fd[0],1,1,1,NULL,1)==-1);
    assert(wire_send(fd[0],1,1,1,payload,WIRE_MAX)==-1);
    close(fd[0]); assert(wire_read(fd[1],&m)==0); close(fd[1]);
    unsigned char header[20];
    wire_put(header,16); wire_put(header+4,WIRE_VERSION); wire_put(header+8,W_STATE);
    wire_put(header+12,1); wire_put(header+16,1);
    for (size_t n=1;n<20;++n) bad(header,n);
    wire_put(header,15); bad(header,20);
    wire_put(header,WIRE_MAX+1); bad(header,20);
    wire_put(header,16); wire_put(header+4,WIRE_VERSION+1); bad(header,20);
    wire_put(header+4,WIRE_VERSION); wire_put(header,20); bad(header,20);
    wire_put(header,WIRE_MAX); bad(header,20); /* Legal length, missing body. */
    uint32_t random=17;
    for (int i=0;i<1000;++i) {
        random=random*1664525u+1013904223u;
        wire_put(header,random); wire_put(header+4,WIRE_VERSION);
        if (random==16) continue;
        bad(header,20); /* No body: malformed lengths must fail closed. */
    }
    puts("PASS wire: endian, coalesced frames, EOF, bounds, truncation, 1000 generated lengths");
    return 0;
}
