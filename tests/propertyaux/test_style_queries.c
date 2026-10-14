#define _GNU_SOURCE
#include <stdint.h>
#include <iiimcf.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <poll.h>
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
static void putbe(unsigned char *p,uint32_t n){p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
static void putle(unsigned char *p,uint32_t n){p[0]=n;p[1]=n>>8;p[2]=n>>16;p[3]=n>>24;}
static uint32_t getbe(const unsigned char *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static int all(int fd,void *v,size_t n,int wr){unsigned char *p=v;while(n){ssize_t r=wr?write(fd,p,n):read(fd,p,n);if(r<0&&errno==EINTR)continue;if(r<=0)return -1;p+=r;n-=(size_t)r;}return 0;}
static int recv_req(uint32_t *type,uint32_t *id,uint32_t *sid,unsigned char **body,uint32_t *n){unsigned char h[20];if(all(server_fd,h,20,0)<0)return -1;uint32_t l=getbe(h);if(l<16||l>1048576)return -1;*type=getbe(h+8);*id=getbe(h+12);*sid=getbe(h+16);*n=l-16;*body=*n?malloc(*n):NULL;return *n&&(!*body||all(server_fd,*body,*n,0)<0)?-1:0;}
static int send_msg(uint32_t type,uint32_t id,uint32_t sid,const unsigned char *p,uint32_t n){unsigned char h[20];putbe(h,n+16);putbe(h+4,3);putbe(h+8,type);putbe(h+12,id);putbe(h+16,sid);if(all(server_fd,h,sizeof(h),1)<0)return -1;return n?all(server_fd,(void*)p,n,1):0;}
static void *worker(void *unused){(void)unused;int l=socket(AF_UNIX,SOCK_STREAM,0);if(l<0)return (void*)1;struct sockaddr_un a={.sun_family=AF_UNIX};strncpy(a.sun_path,getenv("PAUX_WORKER_SOCKET"),sizeof(a.sun_path)-1);unlink(a.sun_path);if(bind(l,(struct sockaddr*)&a,sizeof(a))<0||chmod(a.sun_path,0600)<0||listen(l,1)<0)return (void*)1;server_fd=accept(l,NULL,NULL);if(server_fd<0)return (void*)1;
    for(int round=0;round<3;round++){uint32_t t,id,sid,n;unsigned char *p=NULL;if(recv_req(&t,&id,&sid,&p,&n)<0)return (void*)1;
         if(sid!=1||t!=(round?W_AUX_GET:W_CREATE)){free(p);return (void*)1;}
        if(round){static const uint32_t commands[]={0x04200005,0x04200006};if(n<28||getbe(p)!=4||getbe(p+4)!=4||getbe(p+8)!=1||getbe(p+12)!=4||getbe(p+16)!=1||getbe(p+20)!=commands[round-1]||getbe(p+24)!=0x7354796c){free(p);return (void*)1;}
            /* Preserve relative ../ paths and the supplementary token unit. */
            static const unsigned char path[]={0,0,0,11,0,0x2e,0,0x2e,0,0x2f,0,0x73,0,0x74,0,0x79,0,0x6c,0,0x65,0,0x2d,0xd8,0x3d,0xde,0x42};
            if(n!=28+sizeof(path)||memcmp(p+28,path,sizeof(path))){free(p);return (void*)1;}
            unsigned char result[36];putbe(result,4);putbe(result+4,6);putbe(result+8,2);putbe(result+12,6);putbe(result+16,2);putbe(result+20,commands[round-1]);putbe(result+24,0x7354796c);putbe(result+28,1);putbe(result+32,0);
            /* Reply body carries two strings: empty, then U+1F642 (UTF-16 pair). */
            unsigned char reply[48];memcpy(reply,result,sizeof(result));putbe(reply+36,0);putbe(reply+40,2);reply[44]=0xd8;reply[45]=0x3d;reply[46]=0xde;reply[47]=0x42;
            if(send_msg(106,id,sid,reply,sizeof(reply))<0){free(p);return (void*)1;}unsigned char z[4]={0};send_msg(105,id,sid,z,4);
        }else{unsigned char z[4]={0};if(send_msg(105,id,sid,z,4)<0){free(p);return (void*)1;}}
        free(p);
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
int main(void){
    if(!getenv("PAUX_PIPE_READ_PEER")||!getenv("PAUX_PIPE_WRITE_PEER"))return 2;char path[]="/tmp/style-query-test-XXXXXX";if(!mkdtemp(path)||chmod(path,0700)<0)return 2;char sock[108];snprintf(sock,sizeof(sock),"%s/worker.sock",path);setenv("PAUX_WORKER_SOCKET",sock,1);
    pthread_t th;if(pthread_create(&th,NULL,worker,NULL))return 2;usleep(100000);void *lib=dlopen("./libiiimcf.so.3",RTLD_NOW|RTLD_GLOBAL);if(!lib){fprintf(stderr,"dlopen: %s\n",dlerror());return 2;}
    LOAD(create_handle,create_handle_fn);LOAD(create_context,create_context_fn);LOAD(create_attr,create_attr_fn);put_int_fn put_int=(put_int_fn)dlsym(lib,"iiimcf_attr_put_integer_value");if(!put_int)return 1;LOAD(create_aux_getvalues_event,create_aux_fn);LOAD(forward_event,forward_fn);LOAD(get_next_event,next_fn);LOAD(get_event_type,type_fn);LOAD(get_aux_event_value,aux_value_fn);LOAD(ignore_event,ignore_event_fn);
    IIIMCF_attr a=NULL;if(create_attr(&a)||put_int(a,5,1))return 3;IIIMCF_handle h=NULL;if(create_handle(a,&h))return 3;IIIMCF_context c=NULL;if(create_context(h,a,&c)||!watched)return 3;
    for(int i=0;i<2;i++){IIIMCF_event start=NULL;IIIMCF_event_type st;if(get_next_event(c,&start)||get_event_type(start,&st)||st!=0x80001)return 3;ignore_event(start);}
     IIIMCF_event ev=NULL;const uint32_t commands[]={0x04200005,0x04200006};
     for(int q=0;q<2;q++){IIIMP_card32 values[4]={4,1,commands[q],0x7354796c};IIIMP_card16 text[]={ '.', '.', '/', 's','t','y','l','e','-',0xd83d,0xde42,0 };const IIIMP_card16 *texts[]={text};if(create_aux_getvalues_event(NULL,4,4,values,1,texts,&ev))return 4;if(forward_event(c,ev))return 4;ignore_event(ev);
        IIIMCF_event got=NULL;IIIMCF_event_type et;IIIMP_card32 cl;const IIIMP_card32 *iv;int ni,ns;const IIIMP_card16 **sv;if(get_next_event(c,&got)||get_event_type(got,&et)||et!=0x80005||get_aux_event_value(got,NULL,&cl,&ni,&iv,&ns,&sv)||cl!=4||ni!=6||ns!=2||iv[2]!=commands[q]||iv[3]!=0x7354796c||iv[4]!=1||iv[5]!=0||!sv||sv[0][0]||sv[1][0]!=0xd83d||sv[1][1]!=0xde42||sv[1][2])return 5;ignore_event(got);}
     IIIMP_card32 save[]={4,1,0x04200004,0x7354796c};if(create_aux_getvalues_event(NULL,4,4,save,0,NULL,&ev)||forward_event(c,ev)==0)return 6;ignore_event(ev);
     create_aux_fn create_set=(create_aux_fn)dlsym(lib,"iiimcf_create_aux_setvalues_event");if(!create_set)return 6;if(create_set(NULL,4,4,save,0,NULL,&ev)||forward_event(c,ev)==0)return 6;ignore_event(ev);
     /* Invalid Unicode and overlong counted strings are rejected locally. */
     IIIMP_card32 query[]={4,1,commands[0],0x7354796c};
     IIIMP_card16 low[]={0xdc00,0},high[]={0xd800,0};
     const IIIMP_card16 *bad_text[]={low};
     if(create_aux_getvalues_event(NULL,4,4,query,1,bad_text,&ev)==0)return 7;
     bad_text[0]=high;
     if(create_aux_getvalues_event(NULL,4,4,query,1,bad_text,&ev)==0)return 7;
     IIIMP_card16 *long_text=calloc(4098,sizeof(*long_text));if(!long_text)return 7;
     for(int i=0;i<4097;i++)long_text[i]='x';bad_text[0]=long_text;
     if(create_aux_getvalues_event(NULL,4,4,query,1,bad_text,&ev)||forward_event(c,ev)==0)return 7;
     ignore_event(ev);free(long_text);
     /* A counted NUL followed by data is malformed pipe text, not a token. */
     unsigned char nul_frame[128+28+10]={0};putle(nul_frame,0x12345678);putle(nul_frame+4,0x41545832);putle(nul_frame+8,128);putle(nul_frame+16,0x10000);putle(nul_frame+20,0x10000);putle(nul_frame+24,2);putle(nul_frame+28,4);putle(nul_frame+32,1);putle(nul_frame+36,2);putle(nul_frame+40,0x62);putle(nul_frame+44,38);putle(nul_frame+48,7);putle(nul_frame+52,1);putle(nul_frame+128,7);putle(nul_frame+132,0);putle(nul_frame+136,0xff200000);nul_frame[156]='.';nul_frame[158]='.';nul_frame[160]=0;nul_frame[162]='x';nul_frame[164]=0;
     if(all(4,nul_frame,sizeof(nul_frame),1)<0||!watched(&watch_channel,1,NULL))return 7;
     struct pollfd untouched[]={{.fd=server_fd,.events=POLLIN},{.fd=3,.events=POLLIN}};if(poll(untouched,2,100)!=0)return 6;
    pthread_join(th,NULL);dlclose(lib);unlink(sock);rmdir(path);puts("style query AUX_GET contract PASS (05,06; exact UTF-16/token round-trip; SAVE GET/SET denied locally)");return 0;
}
