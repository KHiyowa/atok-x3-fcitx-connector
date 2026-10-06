#define _GNU_SOURCE
#include "../host/le_host.h"
#include "../ipc/wire.h"
#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static int peer=-1;
static uint32_t request_id;
static settings_state settings;
static void send_message(uint32_t type,uint32_t session,const void *data,uint32_t n)
{
    if (wire_send(peer,type,request_id,session,data,n)<0) {
        fputs("IPC send failed\n",stderr); _Exit(10);
    }
}
static size_t put_text(unsigned char *out,const UTFCHAR *data,size_t n)
{
    if (n>32768 || (n && !data)) { fputs("invalid output text\n",stderr); _Exit(9); }
    wire_put(out,(uint32_t)n);
    for (size_t i=0;i<n;++i) { out[4+2*i]=data[i]>>8; out[5+2*i]=data[i]; }
    return 4+2*n;
}
static void output(void *user,atok_output_kind kind,const void *data)
{
    if (peer<0) return; /* Cleanup callbacks are not IPC replies. */
    host_session *s=user;
    if (kind==ATOK_COMMIT) {
        const IMText *t=data;
        unsigned char buffer[4+2*32768];
        size_t n=put_text(buffer,t->text.utf_chars,t->char_length);
        send_message(W_COMMIT,s->id,buffer,(uint32_t)n);
    } else {
        const IMKeyEventStruct *k=data;
        unsigned char buffer[12];
        wire_put(buffer,k->keyCode); wire_put(buffer+4,k->keyChar); wire_put(buffer+8,k->modifier);
        send_message(W_FORWARD,s->id,buffer,sizeof(buffer));
    }
}
static void snapshot(host_session *s)
{
    atok_adapter *a=&s->ui;
    size_t required=40+6*a->preedit.length;
    for (int i=0;i<a->page_count;++i)
        required+=8+2*(a->candidates[i].length+atok_adapter_comment(a,i)->length);
    if (required>WIRE_MAX-16) { fputs("snapshot output exceeds wire limit\n",stderr); _Exit(9); }
    unsigned char *buffer=malloc(WIRE_MAX-16);
    if (!buffer) _Exit(9);
    int fields[]={a->focused,a->visible,a->total,a->ordinal,a->page_count,
                  a->page_ordinal,a->page_start,a->caret};
    for (int i=0;i<8;++i) wire_put(buffer+4*i,fields[i]);
    size_t n=32+put_text(buffer+32,a->preedit.data,a->preedit.length);
    for (int i=0;i<a->page_count;++i)
        n+=put_text(buffer+n,a->candidates[i].data,a->candidates[i].length);
    wire_put(buffer+n,a->preedit.length); n+=4;
    for (size_t i=0;i<a->preedit.length;++i) { wire_put(buffer+n,a->preedit_feedback[i]); n+=4; }
    for (int i=0;i<a->page_count;++i) {
        const atok_text *comment=atok_adapter_comment(a,i);
        n+=put_text(buffer+n,comment->data,comment->length);
    }
    send_message(W_SNAPSHOT,s->id,buffer,(uint32_t)n);
    free(buffer);
}
static void error(uint32_t session,uint32_t code)
{
    unsigned char data[4]; wire_put(data,code); send_message(W_ERROR,session,data,4);
}
static void settings_snapshot(uint32_t session)
{
    /* Worst case: 64 items with section/key/value and six enum labels. */
    unsigned char *buffer=malloc(WIRE_MAX-16);
    if (!buffer) _Exit(9);
    wire_put(buffer,settings.revision); wire_put(buffer+4,settings.count);
    size_t n=8;
    for (uint32_t i=0;i<settings.count;++i) {
        settings_item *item=&settings.items[i];
        n+=put_text(buffer+n,item->section.data,item->section.length);
        n+=put_text(buffer+n,item->key.data,item->key.length);
        n+=put_text(buffer+n,item->value.data,item->value.length);
        wire_put(buffer+n,item->choices); n+=4;
        for (uint32_t j=0;j<item->choices;++j) {
            wire_put(buffer+n,(uint32_t)item->numbers[j]); n+=4;
            n+=put_text(buffer+n,item->labels[j].data,item->labels[j].length);
        }
    }
    send_message(W_SETTINGS_SNAPSHOT,session,buffer,(uint32_t)n); free(buffer);
}
static int dispatch(const wire_message *m)
{
    uint32_t err=0; int stop=0;
    host_session *s=host_find(m->session);
    uint32_t n=m->length;
    const unsigned char *p=m->data;
    if (!m->request) err=E_REQUEST;
    else if (m->type==W_STOP) {
        if (m->session || n) err=E_REQUEST;
        else stop=1;
    } else if (m->type==W_CREATE) {
        if (!m->session || n) err=E_REQUEST;
        else if (s) err=E_SESSION;
        else {
            int used=0;
            for (int i=0;i<HOST_SESSIONS;++i) if (host_slot(i)) ++used;
            if (used==HOST_SESSIONS) err=E_LIMIT;
            else if (host_create(m->session)<0) err=E_ENGINE;
        }
    } else if (!s) err=E_SESSION;
    else switch (m->type) {
    case W_FOCUS:
        if (n!=4 || wire_u32(p)>1) err=E_REQUEST;
        else if (host_focus(m->session,(int)wire_u32(p))<0) err=E_ENGINE;
        break;
    case W_KEY:
        if (n!=12 || wire_u32(p)>0xffff || wire_u32(p+4)>0xffff ||
            (wire_u32(p+4)>=0xd800 && wire_u32(p+4)<=0xdfff) || wire_u32(p+8)>0xffff)
            err=E_REQUEST;
        else if (host_key(m->session,wire_u32(p),wire_u32(p+4),wire_u32(p+8))<0) err=E_STATE;
        break;
    case W_LOOKUP:
        if (n!=8 || wire_u32(p)>7 || wire_u32(p+4)>65535) err=E_REQUEST;
        else if (host_lookup(m->session,wire_u32(p),wire_u32(p+4))<0) err=E_STATE;
        break;
    case W_DESTROY:
        if (n) err=E_REQUEST;
        else if (host_destroy(m->session)<0) err=E_ENGINE;
        if (!err && settings.owner==m->session) settings.valid=0;
        break;
    case W_STATE: if (n) err=E_REQUEST; break;
    case W_SETTINGS_READ:
        if (n!=4 || wire_u32(p)!=1) err=E_REQUEST;
        else if (!settings.count) err=E_STATE;
        else err=settings_read(&settings,m->session,host_property);
        if (!err) settings_snapshot(m->session);
        break;
    case W_SETTINGS_APPLY:
        if (!settings.count) { err=E_STATE; break; }
        for (int i=0;i<HOST_SESSIONS;++i) {
            host_session *item=host_slot(i);
            if (item && (item->ui.preedit.length || item->ui.visible)) err=E_STATE;
        }
        if (!err) err=settings_apply(&settings,m->session,p,n,host_property);
        if (!err) settings_snapshot(m->session);
        break;
    default: err=E_REQUEST;
    }
    if (err) error(m->session,err);
    else if (!stop) {
        /* A focus operation may also change a different session. */
        for (int i=0;i<HOST_SESSIONS;++i) {
            host_session *item=host_slot(i);
            if (item) snapshot(item);
        }
    }
    unsigned char done[4]; wire_put(done,err);
    send_message(W_DONE,m->session,done,4);
    return stop;
}
int main(int argc,char **argv)
{
    if (argc!=3 && argc!=4) { fprintf(stderr,"usage: %s LE.so /private-directory/worker.sock [external-policy]\n",argv[0]); return 2; }
    if (argc==4 && settings_load(&settings,argv[3])<0) {
        fputs("invalid external settings policy\n",stderr); return 2;
    }
    struct sockaddr_un address={.sun_family=AF_UNIX};
    if (strlen(argv[2])>=sizeof(address.sun_path)) return 2;
    char *parent=strdup(argv[2]);
    if (!parent) return 2;
    char *slash=strrchr(parent,'/');
    if (!slash || slash==parent) { free(parent); return 2; }
    *slash=0;
    struct stat st;
    if (stat(parent,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode & 077)) {
        fputs("Socket parent must be private (0700) and owned by worker UID\n",stderr); free(parent); return 2;
    }
    free(parent);
    umask(077); strcpy(address.sun_path,argv[2]);
    int listener=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
    if (listener<0 || bind(listener,(struct sockaddr *)&address,sizeof(address))<0 || listen(listener,1)<0) {
        perror("socket/bind/listen (existing paths are not removed)"); return 2;
    }
    peer=accept4(listener,NULL,NULL,SOCK_CLOEXEC);
    if (peer<0) { perror("accept"); unlink(argv[2]); return 2; }
    struct ucred cred; socklen_t size=sizeof(cred);
    if (getsockopt(peer,SOL_SOCKET,SO_PEERCRED,&cred,&size)<0 || cred.uid!=geteuid()) {
        fputs("Wrong peer UID\n",stderr); unlink(argv[2]); return 2;
    }
    struct timeval timeout={.tv_sec=10};
    if (setsockopt(peer,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))<0 ||
        setsockopt(peer,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout))<0) return 2;
    close(listener);
    if (host_open(argv[1],output)<0) { fputs("LE initialization failed\n",stderr); unlink(argv[2]); _Exit(9); }
    int status=0;
    for (;;) {
        wire_message m; int rc=wire_read(peer,&m);
        if (rc!=1) { status=rc<0 ? 10 : 0; break; }
        request_id=m.request;
        int stop=dispatch(&m); wire_free(&m);
        if (stop) break;
    }
    close(peer); peer=-1;
    host_close(); unlink(argv[2]);
    _Exit(status); /* Explicit lifecycle, deferred ELF/C++ destructor issue. */
}
