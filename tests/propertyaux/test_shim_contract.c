#define _GNU_SOURCE
#include <stdint.h>
#include <iiimcf.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

enum { W_CREATE=1, W_AUX_GET=8 };

typedef struct _GIOChannel { int fd; } GIOChannel;
typedef unsigned int GIOCondition;
typedef int gboolean;
typedef gboolean (*GIOFunc)(GIOChannel *, GIOCondition, void *);
static GIOFunc watched;
static GIOChannel watch_channel;
GIOChannel *g_io_channel_unix_new(int fd){watch_channel.fd=fd;return &watch_channel;}
void g_io_channel_set_close_on_unref(GIOChannel *c,gboolean b){(void)c;(void)b;}
unsigned int g_io_add_watch(GIOChannel *c,GIOCondition f,GIOFunc cb,void *d){(void)f;(void)d;watched=cb;watch_channel=*c;return 7;}
void g_io_channel_unref(GIOChannel *c){(void)c;}
gboolean g_source_remove(unsigned int id){(void)id;return 1;}

static int server_fd;
static int bad_id_mode;
static int dicut_start_mode;
static void putbe(unsigned char *p,uint32_t n){p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
static uint32_t getbe(const unsigned char *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static void putle(unsigned char *p,uint32_t n){p[0]=n;p[1]=n>>8;p[2]=n>>16;p[3]=n>>24;}
static uint32_t getle(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static int all(int fd,void *v,size_t n,int wr){unsigned char *p=v;while(n){ssize_t r=wr?write(fd,p,n):read(fd,p,n);if(r<0&&errno==EINTR)continue;if(r<=0)return -1;p+=r;n-=(size_t)r;}return 0;}
static int recv_req(uint32_t *type,uint32_t *id,uint32_t *sid,unsigned char **body,uint32_t *n){unsigned char h[20];if(all(server_fd,h,20,0)<0)return -1;uint32_t l=getbe(h);if(l<16||l>1048576)return -1;*type=getbe(h+8);*id=getbe(h+12);*sid=getbe(h+16);*n=l-16;*body=*n?malloc(*n):NULL;return *n&&(!*body||all(server_fd,*body,*n,0)<0)?-1:0;}
static int send_msg(uint32_t type,uint32_t id,uint32_t sid,const unsigned char *p,uint32_t n){unsigned char h[20];putbe(h,n+16);putbe(h+4,3);putbe(h+8,type);putbe(h+12,id);putbe(h+16,sid);for(size_t i=0;i<sizeof(h);i++)if(all(server_fd,h+i,1,1)<0)return -1;for(uint32_t i=0;i<n;i++)if(all(server_fd,(void*)(p+i),1,1)<0)return -1;return 0;}
static void *worker(void *unused){(void)unused;int l=socket(AF_UNIX,SOCK_STREAM,0);if(l<0)return (void*)1;struct sockaddr_un a={.sun_family=AF_UNIX};strncpy(a.sun_path,getenv("PAUX_WORKER_SOCKET"),sizeof(a.sun_path)-1);unlink(a.sun_path);if(bind(l,(struct sockaddr*)&a,sizeof(a))<0||chmod(a.sun_path,0600)<0||listen(l,1)<0)return (void*)1;server_fd=accept(l,NULL,NULL);if(server_fd<0)return (void*)1;
    for(int round=0;round<(bad_id_mode?1:dicut_start_mode?2:3);round++){uint32_t t,id,sid,n;unsigned char *p=NULL;if(recv_req(&t,&id,&sid,&p,&n)<0)return (void*)1;if(t!=(round?(dicut_start_mode?13:W_AUX_GET):dicut_start_mode?12:W_CREATE)||sid!=1)return (void*)1;
        if(!round){unsigned char z[4]={0};send_msg(105,id+(bad_id_mode?1:0),sid,z,4);if(bad_id_mode){free(p);return NULL;}}else{
            if(dicut_start_mode){
                if(n!=42||getbe(p)!=5||getbe(p+4)!=4||getbe(p+8)!=2||
                   getbe(p+20)!=0x05200018||getbe(p+24)!=17)return (void*)1;
                if(getbe(p+28)!=1||p[32]!=0x30||p[33]!=0x42||getbe(p+34)!=2||
                   p[38]!=0xd8||p[39]!=0x3d||p[40]!=0xde||p[41]!=0x00)return (void*)1;
                unsigned char response[36];uint32_t fields[]={5,6,0,6,0,0x05300018,17,1,0};
                for(size_t i=0;i<9;i++)putbe(response+4*i,fields[i]);
                send_msg(106,id,sid,response,sizeof(response));unsigned char z[4]={0};send_msg(105,id,sid,z,4);
                free(p);continue;
            }
            if(n<12||getbe(p)!=4)return (void*)1;uint32_t ni=getbe(p+4);if(ni<3||getbe(p+12+8)!=0xff200000)return (void*)1;
            unsigned char result[26];putbe(result,4);putbe(result+4,1);putbe(result+8,1);putbe(result+12,0x04300003);putbe(result+16,2);result[20]=0x5f;result[21]=0xdc;result[22]=0x7b;result[23]=0x54;
            /* payload is 24 bytes: 12-byte counts, one integer, one count, 2 UTF-16 units */
            send_msg(106,id,sid,result,24);unsigned char snap[1]={0};send_msg(101,id,1,snap,0);unsigned char z[4]={0};send_msg(105,id,sid,z,4);
        }free(p);
    }return NULL;}

typedef IIIMF_status (*create_handle_fn)(IIIMCF_attr,IIIMCF_handle*);
typedef IIIMF_status (*create_context_fn)(IIIMCF_handle,IIIMCF_attr,IIIMCF_context*);
typedef IIIMF_status (*create_attr_fn)(IIIMCF_attr*);
typedef IIIMF_status (*put_int_fn)(IIIMCF_attr,int,int);
typedef IIIMF_status (*create_aux_fn)(const IIIMP_card16*,IIIMP_card32,int,const IIIMP_card32*,int,const IIIMP_card16**,IIIMCF_event*);
typedef IIIMF_status (*forward_fn)(IIIMCF_context,IIIMCF_event);
typedef IIIMF_status (*next_fn)(IIIMCF_context,IIIMCF_event*);
typedef IIIMF_status (*type_fn)(IIIMCF_event,IIIMCF_event_type*);
typedef IIIMF_status (*aux_value_fn)(IIIMCF_event,const IIIMP_card16**,IIIMP_card32*,int*,const IIIMP_card32**,int*,const IIIMP_card16***);
typedef IIIMF_status (*ignore_event_fn)(IIIMCF_event);

#define LOAD(name,type) type name=(type)dlsym(lib,"iiimcf_" #name);if(!name){fprintf(stderr,"missing " #name "\n");return 1;}
int main(int argc,char **argv){
    bad_id_mode=argc>1&&strcmp(argv[1],"badid")==0;
    dicut_start_mode=argc>1&&strcmp(argv[1],"dicut-start")==0;
    if(dicut_start_mode){setenv("ATOK_AUX_TOOL","DicUTAux",1);setenv("ATOK_DICUT_ALLOW_INITIAL_VIEW","1",1);}
    if(!getenv("PAUX_PIPE_READ_PEER")||!getenv("PAUX_PIPE_WRITE_PEER"))return 2;
    char path[]="/tmp/opaux-test-XXXXXX";if(!mkdtemp(path)||chmod(path,0700)<0)return 2;char sock[108];snprintf(sock,sizeof(sock),"%s/worker.sock",path);setenv("PAUX_WORKER_SOCKET",sock,1);
    pthread_t th;if(pthread_create(&th,NULL,worker,NULL))return 2;usleep(100000);
    void *lib=dlopen("./libiiimcf.so.3",RTLD_NOW|RTLD_GLOBAL);if(!lib){fprintf(stderr,"dlopen: %s\n",dlerror());return 2;}
    LOAD(create_handle,create_handle_fn);LOAD(create_context,create_context_fn);LOAD(create_attr,create_attr_fn);put_int_fn put_int=(put_int_fn)dlsym(lib,"iiimcf_attr_put_integer_value");if(!put_int)return 1;LOAD(create_aux_getvalues_event,create_aux_fn);LOAD(forward_event,forward_fn);LOAD(get_next_event,next_fn);LOAD(peek_next_event,next_fn);LOAD(get_event_type,type_fn);LOAD(get_aux_event_value,aux_value_fn);LOAD(ignore_event,ignore_event_fn);
    IIIMCF_attr a=NULL;if(create_attr(&a)||put_int(a,5,1))return 3;IIIMCF_handle h=NULL;if(create_handle(a,&h))return 3;IIIMCF_context c=NULL;
    if(bad_id_mode){int rc=create_context(h,a,&c);void *ret=NULL;pthread_join(th,&ret);unlink(sock);rmdir(path);if(rc==0||ret)return 7;puts("mismatched worker ID rejected");return 0;}
    if(create_context(h,a,&c))return 3;if(!watched)return 3;
    void *stream=*(void**)h;void *sock_data=*(void**)((char*)stream+4);int nfd=*(int*)((char*)sock_data+4);unsigned char awake;if(nfd<5||nfd==3||nfd==4||recv(nfd,&awake,1,MSG_PEEK)!=1)return 3;
    for(int i=0;i<2;i++){IIIMCF_event start=NULL;IIIMCF_event_type st;if(get_next_event(c,&start)||get_event_type(start,&st)||st!=0x80001)return 3;IIIMP_card32 cl;int ni,ns;const IIIMP_card32 *iv;const IIIMP_card16 **sv;if(get_aux_event_value(start,NULL,&cl,&ni,&iv,&ns,&sv)||ns||!sv)return 3;if(dicut_start_mode&&cl!=(i?5u:0u))return 31;ignore_event(start);}
    if(dicut_start_mode){
        create_aux_fn create_set=(create_aux_fn)dlsym(lib,"iiimcf_create_aux_setvalues_event");
        if(!create_set)return 32;
        IIIMCF_event reg=NULL;
        IIIMP_card32 wrong[5]={5,0,1,1,4},correct[5]={5,0,1,1,5};
        if(create_set(NULL,0,5,wrong,0,NULL,&reg)||forward_event(c,reg)==0)return 33;
        ignore_event(reg);
        struct pollfd ready={.fd=3,.events=POLLIN};
        if(poll(&ready,1,50)!=0)return 34;
        if(create_set(NULL,0,5,correct,0,NULL,&reg)||forward_event(c,reg))return 35;
        ignore_event(reg);
        if(poll(&ready,1,1000)!=1||!(ready.revents&POLLIN))return 36;
        unsigned char launch[148];
        if(all(3,launch,sizeof(launch),0)<0||getle(launch+28)!=5||
           getle(launch+40)!=0x5c||getle(launch+48)!=5||getle(launch+52)!=0||
           getle(launch+128)!=5||getle(launch+136)!=0xff100003)return 37;
        /* Synthetic payload, real DicUT namespace: 0x052..., not 0x52.... */
        IIIMP_card16 name[]={'j','p','.','c','o','.','j','u','s','t','s','y','s','t','e','m','.',
                            'a','t','o','k','x','3','.','D','i','c','U','T','A','u','x',0};
        IIIMP_card32 query[]={4,2,0x05200018,17};IIIMCF_event request=NULL;
        IIIMP_card16 hira[]={0x3042,0},emoji[]={0xd83d,0xde00,0};
        const IIIMP_card16 *query_strings[]={hira,emoji};
        char captured[160];snprintf(captured,sizeof(captured),"%s/capture.log",path);
        int capture_fd=open(captured,O_CREAT|O_EXCL|O_WRONLY,0600),saved_stderr=dup(2);
        if(capture_fd<0||saved_stderr<0)return 41;
        fflush(stderr);if(dup2(capture_fd,2)<0)return 41;close(capture_fd);
        const char *diag_before=getenv("ATOK_IPC_DIAG");char *saved_diag=diag_before?strdup(diag_before):NULL;
        setenv("ATOK_IPC_DIAG","1",1);
        setenv("ATOK_DICUT_CAPTURE_PAYLOAD","1",1);
        int capture_status=create_aux_getvalues_event(name,5,4,query,2,query_strings,&request);
        if(!capture_status)capture_status=forward_event(c,request);
        fflush(stderr);dup2(saved_stderr,2);close(saved_stderr);unsetenv("ATOK_DICUT_CAPTURE_PAYLOAD");
        if(saved_diag){setenv("ATOK_IPC_DIAG",saved_diag,1);free(saved_diag);}else unsetenv("ATOK_IPC_DIAG");
        if(capture_status)return 39;
        ignore_event(request);
        FILE *capture_file=fopen(captured,"r");char capture_text[8192]={0};
        if(!capture_file)return 42;
        size_t capture_length=fread(capture_text,1,sizeof(capture_text)-1,capture_file);fclose(capture_file);
        if(!capture_length||!strstr(capture_text,"str0_utf16be=3042")||
           !strstr(capture_text,"str1_utf16be=d83dde00")||
           !strstr(capture_text,"DICUT_CAPTURE event=aux_reply command=0x05200018 ni=6 ns=0"))return 43;
        unlink(captured);
        IIIMCF_event reply=NULL;IIIMP_card32 cls;int ni,ns;const IIIMP_card32 *iv;const IIIMP_card16 **sv;
        if(get_next_event(c,&reply)||get_aux_event_value(reply,NULL,&cls,&ni,&iv,&ns,&sv)||
           cls!=5||ni!=6||ns!=0||iv[2]!=0x05300018||iv[3]!=17)return 40;
        ignore_event(reply);
        void *ret=NULL;pthread_join(th,&ret);if(ret)return 38;
        close(server_fd);dlclose(lib);unlink(sock);rmdir(path);
        puts("DicUT START/registration/Launch use index 5; PropertyAux registration rejected");
        return 0;
    }
    IIIMCF_event empty=(IIIMCF_event)(uintptr_t)1;if(peek_next_event(c,&empty)!=10003||empty!=(IIIMCF_event)(uintptr_t)1)return 3;
    /* Event values are copied before caller storage can disappear. */
    IIIMP_card32 generic[5]={5,0,1,0,0};IIIMP_card16 text[2]={'K',0};const IIIMP_card16 *texts[1]={text};IIIMCF_event ev=NULL;
    if(create_aux_getvalues_event(NULL,4,5,generic,1,texts,&ev))return 4;generic[2]=0x04200004;text[0]='X';
    IIIMP_card32 outclass;int outni,outns;const IIIMP_card32 *outints;const IIIMP_card16 **outstrs;
    if(get_aux_event_value(ev,NULL,&outclass,&outni,&outints,&outns,&outstrs)||outclass!=4||outni!=5||outns!=1||outints[2]!=1||outstrs[0][0]!='K'||outstrs[0][1])return 4;
    if(forward_event(c,ev))return 4;ignore_event(ev);
    create_aux_fn create_set=(create_aux_fn)dlsym(lib,"iiimcf_create_aux_setvalues_event");if(!create_set)return 4;
    IIIMP_card32 generic_control[5]={5,0,1,1,4};if(create_set(NULL,0,5,generic_control,0,NULL,&ev)||forward_event(c,ev))return 4;ignore_event(ev);
    IIIMP_card32 malformed_control[5]={5,0,1,0,1};if(create_set(NULL,0,5,malformed_control,0,NULL,&ev)||forward_event(c,ev)==0)return 4;ignore_event(ev);
    IIIMP_card32 v[7]={7,0,0xff200000,0,0,0,0};if(create_aux_getvalues_event(NULL,4,7,v,0,NULL,&ev))return 4;v[2]=0x04200004;if(forward_event(c,ev))return 4;ignore_event(ev);
    unsigned char launch_header[128];if(all(3,launch_header,sizeof(launch_header),0)<0||getle(launch_header+40)!=0x5c)return 10;
    unsigned char launch[148];memcpy(launch,launch_header,128);if(all(3,launch+128,20,0)<0||getle(launch)!=0x12345678||getle(launch+4)!=0x41545832||getle(launch+40)!=0x5c||getle(launch+28)!=4||getle(launch+128)!=5||getle(launch+136)!=0xff100003)return 4;
    IIIMCF_event got=NULL;if(get_next_event(c,&got))return 5;IIIMCF_event_type et;if(get_event_type(got,&et)||et!=0x80005)return 5;IIIMP_card32 cls;int ni,ns;const IIIMP_card32 *iv;const IIIMP_card16 **sv;if(get_aux_event_value(got,NULL,&cls,&ni,&iv,&ns,&sv)||cls!=4||ni!=1||ns!=1||iv[0]!=0x04300003||!sv||sv[0][0]!=0x5fdc||sv[0][1]!=0x7b54||sv[0][2])return 5;ignore_event(got);
    /* A native pipe GET is relayed through worker AUX_GET and comes back with
     * UTF-16 units plus the pipe protocol's required NUL terminator. */
    unsigned char req[156]={0};putle(req,0x12345678);putle(req+4,0x41545832);putle(req+8,128);putle(req+16,0x10000);putle(req+20,0x10000);putle(req+24,1);putle(req+28,4);putle(req+32,1);putle(req+36,2);putle(req+40,0x63);putle(req+44,28);putle(req+48,7);putle(req+128,7);putle(req+132,0);putle(req+136,0xff200000);
    putle(req+40,0x62);
    if(all(4,req,sizeof(req),1)<0||!watched(&watch_channel,1,NULL))return 5;
    int reply_flags=fcntl(3,F_GETFL);fcntl(3,F_SETFL,reply_flags|O_NONBLOCK);
    unsigned char available;
    if(read(3,&available,1)!=1)return 8;
    fcntl(3,F_SETFL,reply_flags);
    unsigned char pipe_reply[138];pipe_reply[0]=available;if(all(3,pipe_reply+1,sizeof(pipe_reply)-1,0)<0||getle(pipe_reply+40)!=0x63||getle(pipe_reply+28)!=4||getle(pipe_reply+48)!=1||getle(pipe_reply+52)!=1||getle(pipe_reply+128)!=0x04300003||pipe_reply[132]!=0xdc||pipe_reply[133]!=0x5f||pipe_reply[134]!=0x54||pipe_reply[135]!=0x7b||pipe_reply[136]||pipe_reply[137])return 5;
    /* Opcode 0x62 must not relay SAVE or emit any pipe response. */
    putle(req+24,2);putle(req+136,0x04200004);
    if(all(4,req,sizeof(req),1)<0||!watched(&watch_channel,1,NULL))return 6;
    struct pollfd denied[2]={{.fd=server_fd,.events=POLLIN},{.fd=3,.events=POLLIN}};
    int denied_ready=poll(denied,2,100);
    if(denied_ready<0||(denied_ready>0&&(denied[0].revents&POLLIN||denied[1].revents&POLLIN)))return 6;
    IIIMCF_event unsolicited=NULL;if(peek_next_event(c,&unsolicited)!=10003)return 9;
    /* Writes, including SAVE, are denied locally and do not reach the worker. */
    IIIMP_card32 save[5]={5,0,0x04200004,0,0};if(create_aux_getvalues_event(NULL,4,5,save,0,NULL,&ev))return 6;if(forward_event(c,ev)==0)return 6;ignore_event(ev);
    if(create_set(NULL,4,5,save,0,NULL,&ev))return 6;if(forward_event(c,ev)==0)return 6;ignore_event(ev);
    pthread_join(th,NULL);close(server_fd);dlclose(lib);unlink(sock);rmdir(path);puts("shim ABI/worker contract PASS");return 0;
}
