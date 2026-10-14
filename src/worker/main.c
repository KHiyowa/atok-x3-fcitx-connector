#define _GNU_SOURCE
#include "../host/le_host.h"
#include "../host/readonly_policy.h"
#include "../ipc/wire.h"
#include "../ipc/aux_wire.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static int peer=-1;
static uint32_t request_id;
static int ipc_diag;
static uint32_t diag_type, diag_session;
static const char *type_name(uint32_t type)
{
    switch (type) {
    case W_CREATE: return "CREATE"; case W_FOCUS: return "FOCUS";
    case W_KEY: return "KEY"; case W_LOOKUP: return "LOOKUP";
    case W_DESTROY: return "DESTROY"; case W_STATE: return "STATE";
    case W_STOP: return "STOP"; case W_AUX_GET: return "AUX_GET";
    case W_SNAPSHOT: return "SNAPSHOT"; case W_COMMIT: return "COMMIT";
    case W_FORWARD: return "FORWARD"; case W_ERROR: return "ERROR";
    case W_DONE: return "DONE"; case W_AUX_REPLY: return "AUX_REPLY";
    default: return "UNKNOWN";
    }
}
static void diag(const char *stage, long result)
{
    if (ipc_diag) { fprintf(stderr,"IPC_DIAG stage=%s request=%u session=%u type=%s result=%ld errno=%d\n",stage,request_id,diag_session,type_name(diag_type),result,errno); fflush(stderr); }
}
static void send_message(uint32_t type,uint32_t session,const void *data,uint32_t n)
{
    int rc=wire_send(peer,type,request_id,session,data,n);
    if (type==W_DONE) diag("done_send",rc);
    if (rc<0) {
        diag("send_error",rc);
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
static int aux_command_allowed(const uint32_t *v,uint32_t ni,uint32_t ns)
{
    if (ni < 3) return 0;
    uint32_t cmd=v[2];
    if (cmd==0x04200005u || cmd==0x04200006u)
        return readonly_style_query_shape(v,ni,ns);
    if (cmd==0x04200003u) return ni==5 && ns>=2;
    if ((cmd&0xffff0000u)==0x01900000u)
        return ((cmd&0xffffu)>=1 && (cmd&0xffffu)<=17) || (cmd&0xffffu)==19;
    if (cmd==0xff200000u) return ni==7 && ns==0 && v[0]==ni && v[1]==ns;
    if (cmd==0xff200001u) return ni==5 && ns==3;
    if (cmd==0xff200004u || cmd==0xff200006u || cmd==0xff200007u ||
        cmd==0xff200009u || cmd==0xff200012u || cmd==0xff200013u)
        return ni>=2 && v[0]==ni && v[1]==ns;
    return 0;
}
static int aux_get(const wire_message *m)
{
    uint32_t index=0,ni=0,ns=0; aux_value *input=NULL,*output_values=NULL;
    uint32_t out_ni=0,out_ns=0; IMAuxDrawCallbackStruct *reply=NULL;
    uint32_t *integers=NULL,*out_integers=NULL; IMText *texts=NULL; UTFCHAR **storage=NULL;
    unsigned char *encoded=NULL; size_t encoded_len=0; int result=-1, called=0, guard=0;
    /* Decode strings separately from the integer prefix; all offsets are bounded by codec. */
    if (m->length<12 || wire_u32(m->data)!=4) goto done;
    ni=wire_u32(m->data+4); ns=wire_u32(m->data+8); index=4;
    if (!ni || ni>AUX_WIRE_MAX_VALUES || ns>AUX_WIRE_MAX_VALUES ||
        ni>(m->length-12)/4) goto done;
    integers=calloc(ni,sizeof(*integers));
    if (!integers) { result=-2; goto done; }
    for (uint32_t i=0;i<ni;++i) integers[i]=wire_u32(m->data+12+4*i);
    if (!aux_command_allowed(integers,ni,ns)) goto done;
    if (aux_wire_decode(m->data,m->length,&index,&ni,&input,&ns)<0) goto done;
    if (readonly_style_query_shape(integers,ni,ns) &&
        !readonly_style_units(input[0].units,input[0].length)) goto done;
    texts=calloc(ns ? ns : 1,sizeof(*texts)); storage=calloc(ns ? ns : 1,sizeof(*storage));
    if (!texts || !storage) { result=-2; goto done; }
    for (uint32_t i=0;i<ns;++i) {
        texts[i].encoding=UTF16_CODESET; texts[i].char_length=input[i].length;
        if (input[i].length) {
            storage[i]=malloc((size_t)input[i].length*sizeof(UTFCHAR));
            if (!storage[i]) { result=-2; goto done; }
            memcpy(storage[i],input[i].units,(size_t)input[i].length*sizeof(UTFCHAR));
            texts[i].text.utf_chars=storage[i];
        }
    }
    if (readonly_style_query_shape(integers,ni,ns)) {
        if (host_readonly_begin(integers[2])<0) { result=-2; goto done; }
        guard=1;
    }
    if (host_aux_get(m->session,4,(int)ni,(const int *)integers,(int)ns,texts,&reply)<0) { result=-2; goto done; }
    called=1;
    if (!reply || reply->count_integer_values<0 || reply->count_integer_values>4096 ||
        reply->count_string_values<0 || reply->count_string_values>4096 ||
        (reply->count_integer_values && !reply->integer_values) ||
        (reply->count_string_values && !reply->string_values)) { result=-2; goto done; }
    out_ni=(uint32_t)reply->count_integer_values; out_ns=(uint32_t)reply->count_string_values;
    if (out_ni) {
        out_integers=malloc((size_t)out_ni*sizeof(*out_integers));
        if (!out_integers) { result=-2; goto done; }
        for (uint32_t i=0;i<out_ni;++i) out_integers[i]=(uint32_t)reply->integer_values[i];
    }
    output_values=calloc(out_ns ? out_ns : 1,sizeof(*output_values));
    if (!output_values) { result=-2; goto done; }
    for (uint32_t i=0;i<out_ns;++i) {
        IMText *t=&reply->string_values[i];
        if (t->encoding!=UTF16_CODESET || t->char_length>32768 ||
            (t->char_length && !t->text.utf_chars)) { result=-2; goto done; }
        output_values[i].length=(uint32_t)t->char_length;
        output_values[i].units=(uint16_t *)t->text.utf_chars;
    }
    if (aux_wire_encode(4,out_integers,out_ni,output_values,out_ns,&encoded,&encoded_len)<0) { result=-2; goto done; }
    if (ipc_diag) {
        fprintf(stderr,"IPC_DIAG stage=aux_reply_ints request=%u session=%u cmd=0x%08x ni=%u ns=%u ints=",
                m->request,m->session,integers[2],out_ni,out_ns);
        for (uint32_t i=0;i<out_ni;++i)
            fprintf(stderr,"%s%u",i ? "," : "",out_integers[i]);
        fputc('\n',stderr);
        fflush(stderr);
    }
    result=0;
done:
    if (called) host_aux_get_done(m->session);
    if (guard && host_readonly_end()<0) result=-2;
    if (result==0) send_message(W_AUX_REPLY,m->session,encoded,(uint32_t)encoded_len);
    free(encoded); free(out_integers); free(output_values); aux_wire_values_free(input,ns);
    if (storage) { for (uint32_t i=0;i<ns;++i) free(storage[i]); }
    free(storage); free(texts); free(integers);
    return result;
}
static int dispatch(const wire_message *m)
{
    uint32_t err=0; int stop=0;
    host_session *s=host_find(m->session);
    uint32_t n=m->length;
    const unsigned char *p=m->data;
    diag_type=m->type; diag_session=m->session;
    diag("dispatch",m->length);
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
        break;
    case W_STATE: if (n) err=E_REQUEST; break;
    case W_AUX_GET: {
        int rc=aux_get(m);
        if (rc<0) err=rc==-2 ? E_ENGINE : E_REQUEST;
        break;
    }
    default: err=E_REQUEST;
    }
    if (err) { diag("request_error",err); error(m->session,err); }
    else if (!stop) {
        /* A focus operation may also change a different session. */
        for (int i=0;i<HOST_SESSIONS;++i) {
            host_session *item=host_slot(i);
            if (item) snapshot(item);
        }
    }
    unsigned char done[4]; wire_put(done,err);
    send_message(W_DONE,m->session,done,4);
    diag("dispatch_result",err);
    return stop;
}
int main(int argc,char **argv)
{
    setvbuf(stderr,NULL,_IONBF,0);
    const char *diag_env=getenv("ATOK_IPC_DIAG");
    ipc_diag=diag_env && strcmp(diag_env,"1")==0;
    if (argc!=3) { fprintf(stderr,"usage: %s LE.so /private-directory/worker.sock\n",argv[0]); return 2; }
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
    diag("accept",peer<0 ? -1 : 0);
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
        if (rc!=1) { diag("read_end",rc); status=rc<0 ? 10 : 0; break; }
        request_id=m.request;
        diag_type=m.type; diag_session=m.session;
        diag("frame_read",m.length);
        int stop=dispatch(&m); wire_free(&m);
        if (stop) break;
    }
    close(peer); peer=-1;
    diag("disconnect",status);
    host_close(); unlink(argv[2]);
    _Exit(status); /* Explicit lifecycle, deferred ELF/C++ destructor issue. */
}
