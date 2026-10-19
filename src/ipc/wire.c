#include "wire.h"
#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3]; }
void wire_put(unsigned char *p, uint32_t v)
{ p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v; }
/* Wait until a new frame can start. Silence between complete frames is not an
 * error: SO_RCVTIMEO must only bound an incomplete header or payload. */
static int wait_frame_start(int fd)
{
    for (;;) {
        struct pollfd item={.fd=fd,.events=POLLIN};
        int rc=poll(&item,1,-1);
        if (rc<0 && errno==EINTR) continue;
        if (rc<0) return -1;
        if (item.revents & POLLNVAL) { errno=EBADF; return -1; }
        /* POLLHUP/POLLERR still go through read so pending data can be
         * drained and a clean EOF remains distinguishable from a timeout. */
        return 1;
    }
}
static int receive(int fd, void *buffer, size_t n)
{
    size_t done=0;
    while (done<n) {
        ssize_t got=read(fd, (char *)buffer+done, n-done);
        if (got<0 && errno==EINTR) continue;
        if (got<0) return -1;
        if (!got) return done ? -2 : 0;
        done+=(size_t)got;
    }
    return 1;
}
static int transmit(int fd, const void *buffer, size_t n)
{
    size_t done=0;
    while (done<n) {
        ssize_t sent=send(fd, (const char *)buffer+done, n-done, MSG_NOSIGNAL);
        if (sent<0 && errno==EINTR) continue;
        if (sent<=0) return -1;
        done+=(size_t)sent;
    }
    return 1;
}
int wire_read(int fd, wire_message *m)
{
    unsigned char h[20];
    *m=(wire_message){0};
    if (wait_frame_start(fd)!=1) return -1;
    int rc=receive(fd,h,sizeof(h));
    if (rc==0) { errno=0; return 0; } /* Clean EOF, not a timeout. */
    if (rc==-2) { errno=ECONNRESET; return -1; } /* Truncated header. */
    if (rc!=1) return -1; /* Preserve timeout/I/O errno. */
    uint32_t n=wire_u32(h);
    if (n<16 || n>WIRE_MAX || wire_u32(h+4)!=WIRE_VERSION) { errno=EPROTO; return -1; }
    m->type=wire_u32(h+8); m->request=wire_u32(h+12); m->session=wire_u32(h+16);
    m->length=n-16;
    if (m->length) {
        m->data=malloc(m->length);
        if (!m->data) { errno=ENOMEM; return -1; }
        rc=receive(fd,m->data,m->length);
        if (rc!=1) {
            wire_free(m);
            /* Immediate EOF before any payload byte returns 0 from receive();
             * it is still a truncated payload, not a clean frame boundary. */
            if (rc!=-1) errno=ECONNRESET;
            return -1; /* -1 already carries the timeout/I/O errno. */
        }
    }
    return 1;
}
int wire_send(int fd, uint32_t type, uint32_t request, uint32_t session,
              const void *data, uint32_t length)
{
    if (length>WIRE_MAX-16 || (length && !data)) return -1;
    unsigned char h[20];
    wire_put(h,length+16); wire_put(h+4,WIRE_VERSION); wire_put(h+8,type);
    wire_put(h+12,request); wire_put(h+16,session);
    if (transmit(fd,h,sizeof(h))<0) return -1;
    return transmit(fd,data,length);
}
void wire_free(wire_message *m) { free(m->data); *m=(wire_message){0}; }
