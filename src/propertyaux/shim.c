#define _GNU_SOURCE
#include <stdint.h>
#include <iiimcf.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include "../ipc/kana_baseline.h"
#include "../ipc/kana_save_policy.h"

static int diagnostics_enabled(void) {
    const char *v=getenv("ATOK_IPC_DIAG");
    return v && !strcmp(v,"1");
}
#define fprintf(stream, ...) do { if (diagnostics_enabled()) fprintf(stream, __VA_ARGS__); } while (0)
static const char *save_reason_name(kana_save_reason r) { switch(r){case KANA_SAVE_ACCEPTED:return "accepted";case KANA_SAVE_OTHER_CHANGED:return "other_changed";case KANA_SAVE_NO_BASELINE:return "no_baseline";case KANA_SAVE_UNKNOWN_KEY:return "unknown_key";case KANA_SAVE_INVALID_MODE:return "invalid_mode";default:return "invalid";} }
static void save_diag(const char *event,const kana_save_diagnostic *d,uint32_t expected,uint32_t actual,uint32_t retained) { const char *only=getenv("ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY");uint32_t discarded=actual>retained?actual-retained:0;fprintf(stderr,"PAUX_BRIDGE event=%s policy=%s reason=%s changed_mode=%u changed_other=%u key_fingerprint=%016llx expected_pairs=%u actual_pairs=%u retained_pairs=%u discarded_pairs=%u\n",event,only&&!strcmp(only,"1")?"input-method-only":"strict",save_reason_name(d->reason),d->changed_mode,d->changed_other,(unsigned long long)d->key_fingerprint,expected,actual,retained,discarded); }

/* GLib is provided by the GTK host process. Declare only the GIO surface used
 * here so the build needs no host/container development package. */
typedef struct _GIOChannel GIOChannel;
typedef unsigned int guint;
typedef int gboolean;
typedef unsigned int GIOCondition;
typedef gboolean (*GIOFunc)(GIOChannel *, GIOCondition, void *);
typedef void *gpointer;
extern GIOChannel *g_io_channel_unix_new(int);
extern void g_io_channel_set_close_on_unref(GIOChannel *, gboolean);
extern guint g_io_add_watch(GIOChannel *, GIOCondition, GIOFunc, void *);
extern void g_io_channel_unref(GIOChannel *);
extern gboolean g_source_remove(guint);
enum { G_IO_IN=1, G_IO_ERR=8, G_IO_HUP=16, G_IO_NVAL=32 };
#define FALSE 0
#define G_SOURCE_CONTINUE 1

/* Product ABI import set is intentionally limited to abi-plan.md's 18 names. */
typedef struct { int timeout; void *private_data; } ShimStream;
typedef struct { int flags; int fd; int timeout; } ShimSocket;
typedef struct { ShimStream *stream; unsigned char opaque[0x30]; } ShimHandle;
typedef struct { ShimHandle *handle; int ic_id; } ShimContext;

typedef struct { int property, kind; int integer; char *string; } AttrItem;
struct IIIMCF_attr_rec { AttrItem *items; size_t count, capacity; };
struct IIIMCF_event_rec {
    IIIMCF_event_type type;
    IIIMP_card16 *name;
    IIIMP_card32 class_idx;
    int ni, ns;
    IIIMP_card32 *ints;
    IIIMP_card16 **strings;
    struct IIIMCF_event_rec *next;
};
typedef aux_value TextValue;

/* Rename implementations internally so the public ABI wrappers below can
 * report every call without changing product-visible return values. */
#define iiimcf_initialize shim_impl_initialize
#define iiimcf_create_handle shim_impl_create_handle
#define iiimcf_destroy_handle shim_impl_destroy_handle
#define iiimcf_create_context shim_impl_create_context
#define iiimcf_destroy_context shim_impl_destroy_context
#define iiimcf_create_attr shim_impl_create_attr
#define iiimcf_destroy_attr shim_impl_destroy_attr
#define iiimcf_attr_put_string_value shim_impl_attr_put_string_value
#define iiimcf_attr_put_integer_value shim_impl_attr_put_integer_value
#define iiimcf_get_event_type shim_impl_get_event_type
#define iiimcf_create_seticfocus_event shim_impl_create_seticfocus_event
#define iiimcf_create_aux_setvalues_event shim_impl_create_aux_setvalues_event
#define iiimcf_create_aux_getvalues_event shim_impl_create_aux_getvalues_event
#define iiimcf_get_aux_event_value shim_impl_get_aux_event_value
#define iiimcf_forward_event shim_impl_forward_event
#define iiimcf_get_next_event shim_impl_get_next_event
#define iiimcf_peek_next_event shim_impl_peek_next_event
#define iiimcf_ignore_event shim_impl_ignore_event

enum { W_CREATE=1, W_DESTROY=5, W_AUX_GET=8, W_AUX_SAVE=9, W_CREATE_GUI=10, W_NATIVE_SAVE=11,
       W_CREATE_DICUT=12, W_DICUT_INITIAL=13, W_DICUT_SET=14, W_ERROR=104, W_DONE=105,
       W_AUX_REPLY=106, W_SNAPSHOT=101, W_COMMIT=102, W_FORWARD=103 };
static ShimHandle *g_handle;
static ShimContext *g_context;
static ShimSocket *g_socket;
static IIIMCF_attr g_handle_attr, g_context_attr;
static int g_worker=-1, g_pipe_read=-1, g_pipe_write=-1, g_notify[2]={-1,-1};
/* Fixed for the lifetime of the socket; never infer role from later env changes. */
static int g_worker_is_aux_service;
static uint32_t g_request=1, g_pipe_seq=1;
static guint g_pipe_source;
static IIIMCF_event g_head, g_tail;
static int g_launch_queued, g_launch_sent;
static int g_generic_registered;
static kana_baseline *g_kana_baseline;
static int g_kana_save_pending;
static uint32_t g_kana_save_owner;
static int g_native_save_pending;
static int g_native_property_pending;
static uint32_t g_native_save_owner;
static int dicut_tool_mode(void);
static int dicut_initial_enabled(void);
static void aap_note_close_request(uint32_t type,const IIIMP_card16 *name,uint32_t cls,int ni,const IIIMP_card32 *iv,int ns);
static uint32_t gui_aux_index(void){int mode=dicut_tool_mode();return mode==1&&dicut_initial_enabled()?5u:mode==0?4u:0u;}
static int generic_registration(uint32_t cls,const uint32_t *iv,uint32_t ni,uint32_t ns){
    uint32_t expected=gui_aux_index();
    return expected&&cls==0&&iv&&ni==5&&ns==0&&iv[0]==5&&iv[1]==0&&iv[2]==1&&iv[3]==1&&iv[4]==expected;
}
static unsigned char *g_pipe_buffer;
static size_t g_pipe_buffer_len;
static uint32_t g_snapshot_1_count, g_snapshot_2_count, g_commit_count, g_forward_count;
static void api_diag(const char *api,int status){fprintf(stderr,"PAUX_BRIDGE event=api api=%s status=%d\n",api,status);}
static uint32_t g_api_calls;
static size_t queued_events(void){size_t n=0;for(IIIMCF_event e=g_head;e;e=e->next)n++;return n;}
static int context_number(IIIMCF_context c){return c?((ShimContext*)c)->ic_id:0;}
static void api_trace(const char *api,int status,int context,IIIMCF_event e,int property){
    if(!diagnostics_enabled())return;
    if(!strcmp(api,"iiimcf_forward_event")&&e&&e->class_idx==0&&e->ints&&e->ni>0){
        fprintf(stderr,"PAUX_GENERIC_EVENT type=0x%08x ni=%d ns=%d ints=",(uint32_t)e->type,e->ni,e->ns);
        for(int i=0;i<e->ni;i++)fprintf(stderr,"%s%u",i?",":"",e->ints[i]);
        fputc('\n',stderr);
    }
    if(!strcmp(api,"iiimcf_forward_event")&&e&&e->type==0x80003&&e->class_idx==0&&e->ni==5&&e->ns==0&&e->ints&&e->ints[0]==5&&e->ints[1]==0&&e->ints[2]==1&&((e->ints[3]==1&&e->ints[4]==4)||(e->ints[3]==0&&e->ints[4]==1)))
        fprintf(stderr,"PAUX_CONTROL_REG event_type=0x%08x class=%u ni=%d ns=%d i0=%u i1=%u i2=%u i3=%u i4=%u\n",
            (uint32_t)e->type,e->class_idx,e->ni,e->ns,e->ints[0],e->ints[1],e->ints[2],e->ints[3],e->ints[4]);
    fprintf(stderr,"PAUX_HOOK call=%u api=%s status=%d context=%d event_type=0x%08x class=%u command=0x%08x ni=%d ns=%d attr_property=%d queue=%zu\n",
        ++g_api_calls,api,status,context,e?(uint32_t)e->type:0,e?e->class_idx:0,
        e&&e->ni>=3?e->ints[2]:0,e?e->ni:0,e?e->ns:0,property,queued_events());
}
void propertyaux_shim_get_counters(uint32_t *snapshot1,uint32_t *snapshot2,uint32_t *commits,uint32_t *forwards) {
    if(snapshot1)*snapshot1=g_snapshot_1_count;if(snapshot2)*snapshot2=g_snapshot_2_count;
    if(commits)*commits=g_commit_count;if(forwards)*forwards=g_forward_count;
}

static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static void putbe32(unsigned char *p,uint32_t v) { p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v; }
static uint32_t le32(const unsigned char *p) { return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static void putle32(unsigned char *p,uint32_t v) { p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24; }
static int io_all(int fd, void *buf, size_t n, int writing) {
    unsigned char *p=buf;
    while(n) { ssize_t r=writing?write(fd,p,n):read(fd,p,n); if(r<0&&errno==EINTR)continue; if(r<=0)return -1; p+=r;n-=(size_t)r; }
    return 0;
}
static int valid_utf16(const uint16_t *s,size_t n) {
    for(size_t i=0;i<n;i++) { if(s[i]>=0xd800&&s[i]<=0xdbff) { if(++i>=n||s[i]<0xdc00||s[i]>0xdfff)return 0; } else if(s[i]>=0xdc00&&s[i]<=0xdfff)return 0; }
    return 1;
}
static int valid_worker_text(const uint16_t *s,size_t n){for(size_t i=0;i<n;i++)if(!s[i])return 0;return valid_utf16(s,n);}
static void free_event(IIIMCF_event e) {
    if(!e)return; free(e->name);free(e->ints);if(e->strings){for(int i=0;i<e->ns;i++)free(e->strings[i]);free(e->strings);}free(e);
}
static IIIMCF_event make_event(IIIMCF_event_type type,IIIMP_card32 cls,const IIIMP_card32 *iv,int ni,const IIIMP_card16 **sv,int ns) {
    if(ni<0||ns<0||ni>4096||ns>4096||(ni&&!iv)||(ns&&!sv))return NULL;
    IIIMCF_event e=calloc(1,sizeof(*e));if(!e)return NULL;e->type=type;e->class_idx=cls;e->ni=ni;e->ns=ns;
    if(ni){e->ints=malloc((size_t)ni*sizeof(*e->ints));if(!e->ints)goto fail;memcpy(e->ints,iv,(size_t)ni*sizeof(*iv));}
    e->strings=calloc(ns?(size_t)ns:1,sizeof(*e->strings));if(!e->strings)goto fail;
    for(int i=0;i<ns;i++){if(!sv[i])goto fail;size_t n=0;while(n<=32768&&sv[i][n])n++;if(n>32768)goto fail;e->strings[i]=malloc((n+1)*sizeof(uint16_t));if(!e->strings[i])goto fail;memcpy(e->strings[i],sv[i],(n+1)*sizeof(uint16_t));if(!valid_utf16((uint16_t*)e->strings[i],n))goto fail;}
    return e;
fail:free_event(e);return NULL;
}
static void copy_name(IIIMCF_event e,const IIIMP_card16 *name){if(!e||!name)return;size_t n=0;while(n<256&&name[n])n++;if(n==256)return;e->name=malloc((n+1)*sizeof(uint16_t));if(e->name)memcpy(e->name,name,(n+1)*sizeof(uint16_t));}
static void queue_event(IIIMCF_event e) {
    if(!e)return;e->next=NULL;if(g_tail)g_tail->next=e;else g_head=e;g_tail=e;
    if(g_notify[0]>=0){unsigned char b=1;(void)write(g_notify[0],&b,1);}
}
static void enqueue_starts(void) {
    uint32_t index=gui_aux_index();
    queue_event(make_event(0x80001,0,NULL,0,NULL,0));
    queue_event(make_event(0x80001,index,NULL,0,NULL,0));
    fprintf(stderr,"PAUX_BRIDGE event=start_queued generic_class=0 property_class=%u type=0x80001\n",index);
}

/* Worker v3 framing uses the GUI-facing local session IDs 1 and 2 only. */
static int worker_connect(void) {
    const char *path=getenv("ATOK_AUX_SOCKET");g_worker_is_aux_service=path!=NULL;if(!path)path=getenv("PAUX_WORKER_SOCKET"); if(!path||path[0]!='/'||strlen(path)>=sizeof(((struct sockaddr_un*)0)->sun_path))return -1;
    struct stat st,parent;char dir[sizeof(((struct sockaddr_un*)0)->sun_path)];strncpy(dir,path,sizeof(dir)-1);dir[sizeof(dir)-1]=0;char *slash=strrchr(dir,'/');if(!slash||slash==dir)return -1;*slash=0;
    if(lstat(dir,&parent)<0||!S_ISDIR(parent.st_mode)||parent.st_uid!=geteuid()||(parent.st_mode&077)||lstat(path,&st)<0||!S_ISSOCK(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077))return -1;
    int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);if(fd<0)return -1;struct timeval tv={.tv_sec=10};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv));
    struct sockaddr_un a={.sun_family=AF_UNIX};strcpy(a.sun_path,path);
    if(connect(fd,(struct sockaddr*)&a,sizeof(a))<0){close(fd);return -1;}
    struct ucred c;socklen_t n=sizeof(c);if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&c,&n)<0||c.uid!=geteuid()){close(fd);return -1;}
    return fd;
}
static int send_frame(uint32_t type,uint32_t id,uint32_t sid,const unsigned char *payload,uint32_t n) {
    unsigned char h[20];putbe32(h,n+16);putbe32(h+4,3);putbe32(h+8,type);putbe32(h+12,id);putbe32(h+16,sid);
    return io_all(g_worker,h,sizeof(h),1)<0||(n&&io_all(g_worker,(void*)payload,n,1)<0)?-1:0;
}
static int read_frame(uint32_t *type,uint32_t *id,uint32_t *sid,unsigned char **payload,uint32_t *n) {
    unsigned char h[4],meta[16];if(io_all(g_worker,h,4,0)<0)return -1;uint32_t len=be32(h);if(len<16||len>1048576)return -1;
    if(io_all(g_worker,meta,16,0)<0||be32(meta)!=3)return -1;*type=be32(meta+4);*id=be32(meta+8);*sid=be32(meta+12);*n=len-16;
    *payload=*n?malloc(*n):NULL;if(*n&&(!*payload||io_all(g_worker,*payload,*n,0)<0)){free(*payload);return -1;}return 0;
}
static int worker_request(uint32_t type,uint32_t sid,const unsigned char *p,uint32_t n,unsigned char **reply,uint32_t *rn) {
    if(g_worker<0||!g_request)return -1;uint32_t id=g_request++;if(send_frame(type,id,sid,p,n)<0)return -1;
    if(type!=W_AUX_GET)fprintf(stderr,"PAUX_BRIDGE event=worker_control id=%u type=%u session=%u\n",id,type,sid);
      uint32_t command=0,request_ni=0,request_ns=0,request_token=0;
       if((type==W_AUX_GET||type==W_AUX_SAVE||type==W_NATIVE_SAVE||type==W_DICUT_INITIAL||type==W_DICUT_SET)&&p&&n>=12&&(be32(p)==4||be32(p)==5)){request_ni=be32(p+4);request_ns=be32(p+8);if(request_ni>=3&&request_ni<=(n-12)/4){command=be32(p+20);if(request_ni>3)request_token=be32(p+24);}}
      if(type==W_AUX_GET||type==W_AUX_SAVE||type==W_NATIVE_SAVE||type==W_DICUT_INITIAL||type==W_DICUT_SET){
          fprintf(stderr,"PAUX_BRIDGE event=request id=%u session=%u type=%u index=%u command=0x%08x ni=%u ns=%u ints=",id,sid,type,p&&n>=4?be32(p):0,command,request_ni,request_ns);
          for(uint32_t i=0;i<request_ni;i++)fprintf(stderr,"%s%u",i?",":"",be32(p+12+4*i));
          fputc('\n',stderr);
      }
    int reply_count=0,got_error=0,invalid_reply=0;if(reply)*reply=NULL;if(rn)*rn=0;
    for(;;){uint32_t t,ri,rs,sz;unsigned char *body=NULL;if(read_frame(&t,&ri,&rs,&body,&sz)<0)return -1;
        if(ri!=id){free(body);return -1;}
        if(rs!=sid){free(body);return -1;}
        if(t==W_SNAPSHOT){if(rs==1)g_snapshot_1_count++;else if(rs==2)g_snapshot_2_count++;else{free(body);return -1;}free(body);continue;}
        if(t==W_COMMIT||t==W_FORWARD){if(t==W_COMMIT)g_commit_count++;else g_forward_count++;free(body);continue;}
        if(t==W_ERROR){if(sz!=4||got_error){free(body);return -1;}got_error=1;fprintf(stderr,"PAUX_BRIDGE event=error id=%u session=%u code=%u\n",id,rs,be32(body));free(body);continue;}
            if(t==W_AUX_REPLY&&(type==W_AUX_GET||type==W_AUX_SAVE||type==W_NATIVE_SAVE||type==W_DICUT_INITIAL)){reply_count++;if(reply_count>1){invalid_reply=1;free(body);continue;}uint32_t rni=sz>=12?be32(body+4):0,rns=sz>=12?be32(body+8):0;fprintf(stderr,"PAUX_BRIDGE event=reply id=%u session=%u command=0x%08x ni=%u ns=%u\n",id,rs,command,rni,rns);if(sz<12||(be32(body)!=4&&be32(body)!=5)||rni>(sz-12)/4||rni<1||((type==W_DICUT_INITIAL)&&(be32(body)!=5))||(type==W_NATIVE_SAVE&&(rni!=6||rns!=0||sz!=36||be32(body+12)!=6||be32(body+16)!=0||be32(body+20)!=command+0x00100000u||be32(body+24)!=request_token||be32(body+28)!=1||be32(body+32)!=0))||(type==W_AUX_SAVE&&request_token&&(rni<4||be32(body+24)!=request_token))||(type==W_AUX_GET&&command==0x04300003&&(rni!=7||rns>2048||be32(body+20)!=command)))invalid_reply=1;if(reply&&rn){*reply=body;*rn=sz;}else free(body);continue;}
           if(t==W_DONE&&rs==sid&&sz==4){uint32_t error=be32(body);if(type==W_AUX_GET||type==W_AUX_SAVE||type==W_NATIVE_SAVE||type==W_DICUT_INITIAL||type==W_DICUT_SET)fprintf(stderr,"PAUX_BRIDGE event=done id=%u session=%u command=0x%08x code=%u\n",id,rs,command,error);free(body);if(error||got_error||invalid_reply||((type==W_AUX_GET||type==W_AUX_SAVE||type==W_NATIVE_SAVE||type==W_DICUT_INITIAL)&&reply_count!=1)){if(reply&&*reply){free(*reply);*reply=NULL;}if(rn)*rn=0;return -1;}return 0;}
        free(body);return -1;
    }
}
static int kana_save_enabled(void);
static int native_save_enabled(void);
static int worker_create(uint32_t sid) { return worker_request(dicut_tool_mode()==1&&dicut_initial_enabled()?W_CREATE_DICUT:!g_worker_is_aux_service&&(kana_save_enabled()||native_save_enabled())?W_CREATE_GUI:W_CREATE,sid,NULL,0,NULL,NULL); }
static int key_query_shape(const uint32_t *v, int ni, int ns, IIIMCF_event e) {
    if (!v || ni != 4 || ns != 1 || v[0] != 4 || v[1] != 1 ||
        (v[2] != 0x04200005u && v[2] != 0x04200006u) || !e || !e->strings || !e->strings[0]) return 0;
    size_t n=0;
    while (n <= 4096 && e->strings[0][n]) n++;
    if (n > 4096) return 0;
    return valid_utf16((const uint16_t *)e->strings[0],n);
}
static int allowed_command(uint32_t c) {
    return c==0x04200003||c==0xff200000||c==0xff200001||c==0xff200004||c==0xff200006||c==0xff200007||c==0xff200009||c==0xff200012||c==0xff200013;
}
static int kana_save_enabled(void){const char *v=getenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");return v&&!strcmp(v,"1");}
static int native_save_enabled(void){const char *v=getenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE");return v&&!strcmp(v,"1");}
static int dicut_initial_enabled(void){const char *v=getenv("ATOK_DICUT_ALLOW_INITIAL_VIEW");return v&&!strcmp(v,"1");}
/* The dedicated DicUT launch opts into one fixed AUX identity. Until the
 * protocol shapes are established, even the correctly named event fails
 * closed here rather than falling through to PropertyAux index 4. */
static int dicut_tool_mode(void){const char *v=getenv("ATOK_AUX_TOOL");if(!v)return 0;return !strcmp(v,"DicUTAux")?1:-1;}
static int dicut_aux_name_ptr(const IIIMP_card16 *name){static const uint16_t short_name[]={'D','i','c','U','T','A','u','x'};static const uint16_t long_name[]={'j','p','.','c','o','.','j','u','s','t','s','y','s','t','e','m','.','a','t','o','k','x','3','.','D','i','c','U','T','A','u','x'};if(!name)return 0;for(size_t k=0;k<2;k++){const uint16_t *want=k?long_name:short_name;size_t n=k?sizeof(long_name)/sizeof(long_name[0]):sizeof(short_name)/sizeof(short_name[0]),i=0;for(;i<n&&name[i]==want[i];i++){}if(i==n&&name[n]==0)return 1;}return 0;}
static int dicut_aux_name(const IIIMCF_event e){return e?dicut_aux_name_ptr(e->name):0;}
static int dicut_family(uint32_t command){return (command&0xff000000u)==0xff000000u||(command&0xffff0000u)==0x05200000u;}
static int kana_mode_only(void){const char *v=getenv("ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY");return v&&!strcmp(v,"1");}
static aux_value *aux_values(const IIIMCF_event e){if(!e||e->ns<0||(e->ns&&!e->strings))return NULL;aux_value *v=calloc(e->ns?(size_t)e->ns:1,sizeof(*v));if(!v)return NULL;for(int i=0;i<e->ns;i++){if(!e->strings[i]){free(v);return NULL;}size_t n=0;while(n<=32768&&e->strings[i][n])n++;if(n>32768){free(v);return NULL;}v[i].length=(uint32_t)n;v[i].units=(uint16_t*)e->strings[i];}return v;}
static int remember_kana_baseline(IIIMCF_event e){if(!kana_save_enabled())return 0;if(!e||e->ni!=7||!e->ints||e->ints[2]!=0x04300003)goto fail;aux_value *v=aux_values(e);if(!v)goto fail;int fresh=!g_kana_baseline;if(fresh)g_kana_baseline=kana_baseline_new();int r=g_kana_baseline?kana_baseline_record(g_kana_baseline,e->ints,(uint32_t)e->ni,v,(uint32_t)e->ns,e->ints[3]):-1;free(v);if(r<0)goto fail;return 0;
fail:kana_baseline_free(g_kana_baseline);g_kana_baseline=NULL;return -1;}

static int encode_aux(uint32_t cls,const uint32_t *ints,uint32_t ni,const TextValue *ss,uint32_t ns,unsigned char **out,uint32_t *olen) {
    if((cls!=4&&cls!=5)||ni>4096||ns>4096||(ni&&!ints)||(ns&&!ss))return -1;size_t n=12+(size_t)ni*4;
    for(uint32_t i=0;i<ns;i++){if(ss[i].length>32768||(ss[i].length&&!ss[i].units)||n>1048576-20-4-2*(size_t)ss[i].length)return -1;n+=4+2*(size_t)ss[i].length;}
    unsigned char *p=malloc(n);if(!p)return -1;putbe32(p,cls);putbe32(p+4,ni);putbe32(p+8,ns);size_t off=12;
    for(uint32_t i=0;i<ni;i++,off+=4)putbe32(p+off,ints[i]);for(uint32_t i=0;i<ns;i++){putbe32(p+off,ss[i].length);off+=4;for(uint32_t j=0;j<ss[i].length;j++,off+=2){p[off]=ss[i].units[j]>>8;p[off+1]=ss[i].units[j];}}
    *out=p;*olen=(uint32_t)n;return 0;
}
static int decode_reply(const unsigned char *p,uint32_t n,IIIMCF_event *e) {
    if(n<12||(be32(p)!=4&&be32(p)!=5))return -1;uint32_t cls=be32(p),ni=be32(p+4),ns=be32(p+8);if(ni>4096||ns>4096||ni>(n-12)/4)return -1;
    size_t off=12+(size_t)ni*4;uint32_t *iv=ni?malloc((size_t)ni*4):NULL;const IIIMP_card16 **sv=ns?calloc(ns,sizeof(*sv)):NULL;IIIMP_card16 **owned=ns?calloc(ns,sizeof(*owned)):NULL;
    if((ni&&!iv)||(ns&&(!sv||!owned)))goto bad;for(uint32_t i=0;i<ni;i++)iv[i]=be32(p+12+4*i);
    for(uint32_t i=0;i<ns;i++){if(n-off<4)goto bad;uint32_t l=be32(p+off);off+=4;if(l>32768||l>(n-off)/2)goto bad;owned[i]=calloc((size_t)l+1,2);if(!owned[i])goto bad;for(uint32_t j=0;j<l;j++)owned[i][j]=(uint16_t)((p[off+2*j]<<8)|p[off+2*j+1]);if(!valid_worker_text((uint16_t*)owned[i],l))goto bad;sv[i]=owned[i];off+=2*(size_t)l;}
    if(off!=n)goto bad;*e=make_event(0x80005,cls,iv,(int)ni,sv,(int)ns);for(uint32_t i=0;i<ns;i++)free(owned[i]);free(owned);free(sv);free(iv);return *e?0:-1;
bad:if(owned){for(uint32_t i=0;i<ns;i++)free(owned[i]);}free(owned);free(sv);free(iv);return -1;
}
static int pipe_write_frame(uint32_t cls,uint32_t opcode,const uint32_t *iv,uint32_t ni,const TextValue *ss,uint32_t ns);
static void dicut_capture_reply(uint32_t command,const unsigned char *p,uint32_t n) {
    const char *capture=getenv("ATOK_DICUT_CAPTURE_PAYLOAD");
    if(!capture||strcmp(capture,"1")||
       (command!=0xff200010&&command!=0xff200001&&
        (command&0xffff0000u)!=0x05200000u)||!p||n<12)return;
    uint32_t ni=be32(p+4),ns=be32(p+8);if(ni>(n-12)/4)return;size_t off=12+(size_t)ni*4;
    fprintf(stderr,"DICUT_CAPTURE event=aux_reply command=0x%08x ni=%u ns=%u ints=",command,ni,ns);
    for(uint32_t i=0;i<ni;i++)fprintf(stderr,"%s%u",i?",":"",be32(p+12+4*i));
    for(uint32_t i=0;i<ns;i++){
        if(n-off<4)return;uint32_t len=be32(p+off);off+=4;if(len>32768||len>(n-off)/2)return;
        fprintf(stderr," str%u_utf16be=",i);for(uint32_t j=0;j<len;j++)fprintf(stderr,"%02x%02x",p[off+2*j],p[off+2*j+1]);off+=2*(size_t)len;
    }
    if(off==n){fputc('\n',stderr);fflush(stderr);}
}
static int dicut_event(uint32_t op,uint32_t *iv,uint32_t ni,TextValue *ss,uint32_t ns,
                       const IIIMP_card16 *name,uint32_t sid,int from_pipe) {
    unsigned char *payload=NULL,*reply=NULL;uint32_t plen=0,rlen=0;
    if(dicut_tool_mode()!=1||!dicut_initial_enabled()||ni<3||!iv||iv[0]!=ni||iv[1]!=ns||!dicut_family(iv[2]))return 12;
    if(ns&&!ss)return 12;
    const char *capture=getenv("ATOK_DICUT_CAPTURE_PAYLOAD");
    if(capture&&!strcmp(capture,"1")&&op==0x62&&
       (iv[2]==0x05200018u||iv[2]==0x0520002cu)){
        fprintf(stderr,"DICUT_CAPTURE event=aux_request session=%u index=5 command=0x%08x ni=%u ns=%u ints=",sid,iv[2],ni,ns);
        for(uint32_t i=0;i<ni;i++)fprintf(stderr,"%s%u",i?",":"",iv[i]);
        for(uint32_t i=0;i<ns;i++){fprintf(stderr," str%u_utf16be=",i);for(uint32_t j=0;j<ss[i].length&&ss[i].units;j++)fprintf(stderr,"%02x%02x",ss[i].units[j]>>8,ss[i].units[j]&0xff);}
        fputc('\n',stderr);fflush(stderr);
    }
    if(encode_aux(5,iv,ni,ss,ns,&payload,&plen)<0)return 12;
    uint32_t type=op==0x62?W_DICUT_INITIAL:op==0x60?W_DICUT_SET:0;
    if(!type){free(payload);return 12;}
    int rc=worker_request(type,sid,payload,plen,type==W_DICUT_INITIAL?&reply:NULL,type==W_DICUT_INITIAL?&rlen:NULL);
    free(payload);if(rc<0){free(reply);return 1001;}
    if(type==W_DICUT_INITIAL){
        dicut_capture_reply(iv[2],reply,rlen);
        IIIMCF_event event=NULL;
        if(decode_reply(reply,rlen,&event)<0||event->class_idx!=5){free(reply);free_event(event);return 1001;}
        if(name)copy_name(event,name);
        if(from_pipe){TextValue *values=event->ns?calloc((size_t)event->ns,sizeof(*values)):NULL;
            if(event->ns&&!values){free_event(event);free(reply);return 11;}
            for(int i=0;i<event->ns;i++){size_t n=0;while(event->strings[i][n])n++;values[i].length=(uint32_t)n;values[i].units=(uint16_t*)event->strings[i];}
            rc=pipe_write_frame(5,0x63,event->ints,(uint32_t)event->ni,values,(uint32_t)event->ns);
            free(values);
        }else queue_event(event);
        if(from_pipe)free_event(event);
        free(reply);return rc<0?1001:0;
    }
    return 0;
}

/* 128-byte little-endian PropertyAux pipe header and bounded UTF-16 body. */
static int pipe_write_frame(uint32_t cls,uint32_t opcode,const uint32_t *iv,uint32_t ni,const TextValue *ss,uint32_t ns) {
    if(g_pipe_write<0||!g_pipe_seq||ni>4096||ns>4096)return -1;size_t total=128+(size_t)ni*4;
    for(uint32_t i=0;i<ns;i++){size_t n=(size_t)ss[i].length+1;if(n>32768||total>1048576-2*n)return -1;total+=2*n;}
    unsigned char *b=calloc(1,total);if(!b)return -1;putle32(b,0x12345678);putle32(b+4,0x41545832);putle32(b+8,128);putle32(b+16,0x10000);putle32(b+20,0x10000);putle32(b+24,g_pipe_seq++);putle32(b+28,cls);putle32(b+32,1);putle32(b+36,2);putle32(b+40,opcode);putle32(b+44,(uint32_t)(total-128));putle32(b+48,ni);putle32(b+52,ns);
    size_t o=128;for(uint32_t i=0;i<ni;i++,o+=4)putle32(b+o,iv[i]);for(uint32_t i=0;i<ns;i++){for(uint32_t j=0;j<ss[i].length;j++,o+=2){b[o]=ss[i].units[j];b[o+1]=ss[i].units[j]>>8;}o+=2;}
    int rc=io_all(g_pipe_write,b,total,1);free(b);return rc;
}
static int parse_pipe(const unsigned char *b,size_t total,uint32_t *cls,uint32_t *op,uint32_t **iv,uint32_t *ni,TextValue **ss,uint32_t *ns) {
    if(total<128||le32(b)!=0x12345678||le32(b+4)!=0x41545832||le32(b+8)!=128)return -1;uint32_t body=le32(b+44);*ni=le32(b+48);*ns=le32(b+52);*cls=le32(b+28);*op=le32(b+40);
    if(body!=total-128||*ni>4096||*ns>4096||*ni>(body/4))return -1;size_t off=128;*iv=*ni?calloc(*ni,4):NULL;*ss=*ns?calloc(*ns,sizeof(**ss)):NULL;if((*ni&&!*iv)||(*ns&&!*ss))goto fail;
    for(uint32_t i=0;i<*ni;i++,off+=4)(*iv)[i]=le32(b+off);
    for(uint32_t i=0;i<*ns;i++){size_t start=off;while(off+1<total&&(b[off]||b[off+1]))off+=2;if(off+1>=total)goto fail;uint32_t l=(uint32_t)((off-start)/2);if(l>32768)goto fail;uint16_t *u=l?malloc((size_t)l*2):NULL;if(l&&!u)goto fail;for(uint32_t j=0;j<l;j++)u[j]=(uint16_t)(b[start+2*j]|(uint16_t)b[start+2*j+1]<<8);if(l&&!valid_utf16(u,l)){free(u);goto fail;}(*ss)[i].length=l;(*ss)[i].units=u;off+=2;}
    if(off!=total)goto fail;return 0;
fail:free(*iv);*iv=NULL;if(*ss){for(uint32_t i=0;i<*ns;i++)free((*ss)[i].units);free(*ss);*ss=NULL;}return -1;
}
static void free_texts(TextValue *s,uint32_t n){if(s){for(uint32_t i=0;i<n;i++)free(s[i].units);free(s);}}

static void send_launch(void) {
    if(g_launch_sent||!g_launch_queued||!g_generic_registered)return;uint32_t q[5]={5,0,0xff100003,0,0};uint32_t index=gui_aux_index();int rc=index?pipe_write_frame(index,0x5c,q,5,NULL,0):-1;fprintf(stderr,"PAUX_BRIDGE event=launch class=%u command=0x%08x result=%d\n",index,q[2],rc);if(rc==0)g_launch_sent=1;
}
static void handle_pipe_request(uint32_t cls,uint32_t op,uint32_t *iv,uint32_t ni,TextValue *ss,uint32_t ns) {
    if(generic_registration(cls,iv,ni,ns)){g_generic_registered=1;return;}
    if(cls==5){(void)dicut_event(op,iv,ni,ss,ns,NULL,context_number((IIIMCF_context)g_context)==2?2u:1u,1);return;}
    if(cls!=4||ni<3)return;uint32_t cmd=iv[2];
    /* Registration is local metadata only. Never claim persistence succeeded. */
    if(op==0x5c&&ni==5&&iv[0]==5&&iv[1]==0&&cmd==1)return;
    int native=op==0x62&&native_save_enabled()&&(cmd==0x04200004||cmd==0x04200008||cmd==0x04200009||cmd==0x0420000a||cmd==0x0420000b);
    uint32_t sid=context_number((IIIMCF_context)g_context)==2?2u:1u;
    int native_finish=native&&(cmd==0x0420000a||cmd==0x0420000b)&&g_native_save_pending&&g_native_save_owner==sid;
    int save=op==0x62&&cmd==0x04200004&&kana_save_enabled()&&!native;
    int finish=op==0x62&&cmd==0x0420000a&&kana_save_enabled()&&g_kana_save_pending&&g_kana_save_owner==(context_number((IIIMCF_context)g_context)==2?2u:1u);
    if((op!=0x62&&op!=0x63)||(!save&&!finish&&!native&&!allowed_command(cmd))||
       (native&&(g_kana_save_pending||(g_native_save_pending&&g_native_save_owner!=sid)))||
       (!native&&g_native_save_pending)||(native&&(cmd==0x0420000a||cmd==0x0420000b)&&!native_finish))return;
    unsigned char *payload=NULL,*reply=NULL;uint32_t plen=0,rlen=0;
    if(encode_aux(4,iv,ni,ss,ns,&payload,&plen)<0)return;
    int starts_pending=0;
    if(save){uint32_t rewritten[5],ons=0;aux_value selected[3];kana_save_diagnostic d={0};int rc=g_kana_baseline?(kana_mode_only()?kana_baseline_prepare_mode_only(g_kana_baseline,iv,ni,(const aux_value*)ss,ns,rewritten,selected,&ons,&d):kana_baseline_prepare_save_diagnosed(g_kana_baseline,iv,ni,(const aux_value*)ss,ns,rewritten,selected,&ons,&d)):-1;if(rc<0){save_diag("save_rejected",&d,ni>=5?iv[4]:0,ns>0?(ns-1)/2:0,0);free(payload);return;}save_diag("save_prepared",&d,ni>=5?iv[4]:0,ns>0?(ns-1)/2:0,ons==3?1:0);starts_pending=ons==3||kana_mode_only();free(payload);payload=NULL;if(encode_aux(4,rewritten,5,selected,ons,&payload,&plen)<0)return;}
    if(finish&&!kana_finish_allowed(iv,ni,ns,1,g_kana_save_pending&&g_kana_save_owner==sid)){free(payload);return;}
    int rc=worker_request(native?W_NATIVE_SAVE:save||finish?W_AUX_SAVE:W_AUX_GET,sid,payload,plen,&reply,&rlen);free(payload);if(rc<0){free(reply);if(save||finish){g_kana_save_pending=0;g_kana_save_owner=0;}if(native){g_native_save_pending=0;g_native_save_owner=0;}return;}
    IIIMCF_event e=NULL;if(decode_reply(reply,rlen,&e)==0){
        if(!save&&!finish&&cmd==0x04200003)(void)remember_kana_baseline(e);
        TextValue *values=e->ns?calloc((size_t)e->ns,sizeof(*values)):NULL;
        if(!e->ns||values){for(int i=0;i<e->ns;i++){size_t l=0;while(e->strings[i][l])l++;values[i].length=(uint32_t)l;values[i].units=(uint16_t*)e->strings[i];}
            if(pipe_write_frame(4,0x63,e->ints,(uint32_t)e->ni,values,(uint32_t)e->ns)==0){if(save){if(starts_pending){g_kana_save_pending=1;g_kana_save_owner=sid;}}else if(finish){g_kana_save_pending=0;g_kana_save_owner=0;}if(native){if(native_finish){if(cmd==0x0420000a||(cmd==0x0420000b&&!g_native_property_pending)){g_native_save_pending=0;g_native_save_owner=0;}if(cmd==0x0420000a)g_native_property_pending=0;}else{g_native_save_pending=1;g_native_save_owner=sid;if(cmd==0x04200004)g_native_property_pending=1;}}}free(values);}
        free_event(e);
        if(cmd==0xff200000){g_launch_queued=1;send_launch();}}
    free(reply);
}
static gboolean pipe_readable(GIOChannel *ch,GIOCondition cond,gpointer data) {
    (void)ch;(void)data;if(cond&(G_IO_ERR|G_IO_HUP|G_IO_NVAL))return FALSE;
    unsigned char chunk[8192];for(;;){ssize_t r=read(g_pipe_read,chunk,sizeof(chunk));if(r<0&&(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR))break;if(r<=0)break;
        if(g_pipe_buffer_len+(size_t)r>1048576+128){g_pipe_buffer_len=0;break;}unsigned char *nb=realloc(g_pipe_buffer,g_pipe_buffer_len+(size_t)r);if(!nb)break;g_pipe_buffer=nb;memcpy(nb+g_pipe_buffer_len,chunk,(size_t)r);g_pipe_buffer_len+=(size_t)r;
        for(;;){if(g_pipe_buffer_len<128)break;uint32_t body=le32(g_pipe_buffer+44);if(body>1048576-128){g_pipe_buffer_len=0;break;}size_t total=128+(size_t)body;if(g_pipe_buffer_len<total)break;
            uint32_t cls=0,op=0,ni=0,ns=0,*iv=NULL;TextValue *ss=NULL;if(parse_pipe(g_pipe_buffer,total,&cls,&op,&iv,&ni,&ss,&ns)==0){fprintf(stderr,"PAUX_BRIDGE event=pipe_in sequence=%u class=%u opcode=0x%08x command=0x%08x ni=%u ns=%u\n",le32(g_pipe_buffer+24),cls,op,ni>=3?iv[2]:0,ni,ns);handle_pipe_request(cls,op,iv,ni,ss,ns);}
            free(iv);free_texts(ss,ns);memmove(g_pipe_buffer,g_pipe_buffer+total,g_pipe_buffer_len-total);g_pipe_buffer_len-=total;
        }
    }
    return G_SOURCE_CONTINUE;
}
static int start_pipe_watch(void) {
    const char *r=getenv("PAUX_PIPE_READ_PEER"),*w=getenv("PAUX_PIPE_WRITE_PEER");if(!r||!w)return -1;char *e1,*e2;long a=strtol(r,&e1,10),b=strtol(w,&e2,10);if(*e1||*e2||a<10||b<10||a==b||a>INT_MAX||b>INT_MAX)return -1;
    struct stat ar,br;if(fstat((int)a,&ar)<0||fstat((int)b,&br)<0||!S_ISFIFO(ar.st_mode)||!S_ISFIFO(br.st_mode)||ar.st_ino==br.st_ino)return -1;
    g_pipe_write=(int)a;g_pipe_read=(int)b;int fl=fcntl(g_pipe_read,F_GETFL);if(fl>=0)fcntl(g_pipe_read,F_SETFL,fl|O_NONBLOCK);
    GIOChannel *c=g_io_channel_unix_new(g_pipe_read);g_io_channel_set_close_on_unref(c,FALSE);g_pipe_source=g_io_add_watch(c,G_IO_IN|G_IO_ERR|G_IO_HUP,pipe_readable,NULL);g_io_channel_unref(c);return g_pipe_source?0:-1;
}

/* Exported IIIMCF subset. Attrs use the public property IDs and own strings. */
IIIMF_status iiimcf_initialize(IIIMCF_attr a){(void)a;api_diag("initialize",0);return 0;}
IIIMF_status iiimcf_create_attr(IIIMCF_attr *a){if(!a)return 12;*a=calloc(1,sizeof(**a));return *a?0:11;}
IIIMF_status iiimcf_destroy_attr(IIIMCF_attr a){if(!a)return 12;for(size_t i=0;i<a->count;i++)free(a->items[i].string);free(a->items);free(a);return 0;}
static IIIMF_status attr_add(IIIMCF_attr a,int p,int kind,int v,const char *s){if(!a)return 12;if(a->count==a->capacity){size_t n=a->capacity?a->capacity*2:8;AttrItem *q=realloc(a->items,n*sizeof(*q));if(!q)return 11;a->items=q;a->capacity=n;}AttrItem *x=&a->items[a->count++];*x=(AttrItem){.property=p,.kind=kind,.integer=v,.string=s?strdup(s):NULL};if(s&&!x->string){a->count--;return 11;}return 0;}
static IIIMCF_attr clone_attr(IIIMCF_attr src){IIIMCF_attr dst=calloc(1,sizeof(*dst));if(!dst)return NULL;if(src)for(size_t i=0;i<src->count;i++)if(attr_add(dst,src->items[i].property,src->items[i].kind,src->items[i].integer,src->items[i].string)!=0){iiimcf_destroy_attr(dst);return NULL;}return dst;}
IIIMF_status iiimcf_attr_put_integer_value(IIIMCF_attr a,int p,int v){return attr_add(a,p,1,v,NULL);}
IIIMF_status iiimcf_attr_put_string_value(IIIMCF_attr a,int p,const char *s){return s?attr_add(a,p,2,0,s):12;}
IIIMF_status iiimcf_create_handle(IIIMCF_attr a,IIIMCF_handle *out){if(!out){api_diag("create_handle",12);return 12;}ShimHandle *h=calloc(1,sizeof(*h));ShimStream *st=calloc(1,sizeof(*st));ShimSocket *so=calloc(1,sizeof(*so));if(!h||!st||!so)goto fail;g_handle_attr=clone_attr(a);if(!g_handle_attr)goto fail;
    if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,g_notify)<0)goto fail;fcntl(g_notify[1],F_SETFL,fcntl(g_notify[1],F_GETFL)|O_NONBLOCK);fcntl(g_notify[0],F_SETFL,fcntl(g_notify[0],F_GETFL)|O_NONBLOCK);so->fd=g_notify[1];st->private_data=so;h->stream=st;g_handle=h;g_socket=so;*out=(IIIMCF_handle)h;api_diag("create_handle",0);return 0;
fail:if(g_handle_attr){iiimcf_destroy_attr(g_handle_attr);g_handle_attr=NULL;}free(h);free(st);free(so);api_diag("create_handle",11);return 11;}
IIIMF_status iiimcf_destroy_handle(IIIMCF_handle x){ShimHandle *h=(ShimHandle*)x;if(!h)return 12;if(g_worker>=0){(void)worker_request(W_DESTROY,1,NULL,0,NULL,NULL);close(g_worker);g_worker=-1;}g_worker_is_aux_service=0;if(g_pipe_source){g_source_remove(g_pipe_source);g_pipe_source=0;}if(g_notify[0]>=0)close(g_notify[0]);if(g_notify[1]>=0)close(g_notify[1]);free(g_pipe_buffer);g_pipe_buffer=NULL;g_pipe_buffer_len=0;kana_baseline_free(g_kana_baseline);g_kana_baseline=NULL;g_kana_save_pending=0;g_kana_save_owner=0;free(h->stream->private_data);free(h->stream);free(h);g_handle=NULL;g_context=NULL;g_socket=NULL;if(g_handle_attr){iiimcf_destroy_attr(g_handle_attr);g_handle_attr=NULL;}if(g_context_attr){iiimcf_destroy_attr(g_context_attr);g_context_attr=NULL;}while(g_head){IIIMCF_event e=g_head;g_head=e->next;free_event(e);}g_tail=NULL;return 0;}
IIIMF_status iiimcf_create_context(IIIMCF_handle h,IIIMCF_attr a,IIIMCF_context *out){if(!h||!out){api_diag("create_context",12);return 12;}g_context_attr=clone_attr(a);if(!g_context_attr){api_diag("create_context",11);return 11;}int first=g_worker<0;if(first){g_worker=worker_connect();if(g_worker<0){iiimcf_destroy_attr(g_context_attr);g_context_attr=NULL;api_diag("create_context_connect",1001);api_diag("create_context",1001);return 1001;}if(worker_create(1)<0){close(g_worker);g_worker=-1;iiimcf_destroy_attr(g_context_attr);g_context_attr=NULL;api_diag("create_context_worker_create",1001);api_diag("create_context",1001);return 1001;}}else if(worker_create(2)<0){api_diag("create_context_alias",1001);return 1001;}
     ShimContext *c=calloc(1,sizeof(*c));if(!c){api_diag("create_context",11);return 11;}c->handle=(ShimHandle*)h;c->ic_id=first?1:2;g_context=c;*out=(IIIMCF_context)c;if(first&&start_pipe_watch()<0){(void)worker_request(W_DESTROY,1,NULL,0,NULL,NULL);close(g_worker);g_worker=-1;free(c);g_context=NULL;*out=NULL;api_diag("create_context_pipe_watch",1001);api_diag("create_context",1001);return 1001;}if(first)enqueue_starts();api_diag("create_context",0);return 0;}
IIIMF_status iiimcf_destroy_context(IIIMCF_context c){if(!c)return 12;int sid=context_number(c);if(sid==2&&g_worker>=0)(void)worker_request(W_DESTROY,2,NULL,0,NULL,NULL);free(c);g_context=NULL;if(g_context_attr){iiimcf_destroy_attr(g_context_attr);g_context_attr=NULL;}return 0;}
IIIMF_status iiimcf_create_seticfocus_event(IIIMCF_event *e){if(!e)return 12;*e=make_event(0x3000,0,NULL,0,NULL,0);return *e?0:11;}
IIIMF_status iiimcf_create_aux_getvalues_event(const IIIMP_card16 *name,IIIMP_card32 cls,int ni,const IIIMP_card32 *iv,int ns,const IIIMP_card16 **sv,IIIMCF_event *out){if(!out)return 12;*out=make_event(0x80005,cls,iv,ni,sv,ns);copy_name(*out,name);return *out?0:12;}
IIIMF_status iiimcf_create_aux_setvalues_event(const IIIMP_card16 *name,IIIMP_card32 cls,int ni,const IIIMP_card32 *iv,int ns,const IIIMP_card16 **sv,IIIMCF_event *out){if(!out)return 12;*out=make_event(0x80003,cls,iv,ni,sv,ns);copy_name(*out,name);return *out?0:12;}
IIIMF_status iiimcf_get_aux_event_value(IIIMCF_event x,const IIIMP_card16 **name,IIIMP_card32 *cls,int *ni,const IIIMP_card32 **iv,int *ns,const IIIMP_card16 ***sv){(void)name;if(!x||!cls||!ni||!iv||!ns||!sv)return 12;*cls=x->class_idx;*ni=x->ni;*iv=x->ints;*ns=x->ns;*sv=(const IIIMP_card16**)x->strings;return 0;}
IIIMF_status iiimcf_get_event_type(IIIMCF_event e,IIIMCF_event_type *t){if(!e||!t)return 12;*t=e->type;return 0;}
IIIMF_status iiimcf_peek_next_event(IIIMCF_context c,IIIMCF_event *e){(void)c;if(!e)return 12;if(!g_head)return 10003;*e=g_head;return 0;}
IIIMF_status iiimcf_get_next_event(IIIMCF_context c,IIIMCF_event *e){(void)c;if(!e)return 12;if(!g_head)return 10003;*e=g_head;g_head=g_head->next;if(!g_head)g_tail=NULL;unsigned char b;(void)read(g_notify[1],&b,1);return 0;}
IIIMF_status iiimcf_ignore_event(IIIMCF_event e){if(!e)return 12;IIIMCF_event *p=&g_head;while(*p&&*p!=e)p=&(*p)->next;if(*p){*p=e->next;if(g_tail==e){g_tail=NULL;for(IIIMCF_event x=g_head;x;x=x->next)g_tail=x;}}free_event(e);return 0;}
IIIMF_status iiimcf_forward_event(IIIMCF_context c,IIIMCF_event e){
    if(!c||!e)return 12;
    if(e->type==0x3000)return 0;
    /* DicUTAux emits the generic AUX registration before index-5 traffic.
       Consume only the observed empty class-0 registration shape locally. */
    if(dicut_tool_mode()==1&&dicut_initial_enabled()&&e->type==0x80003&&
       generic_registration(e->class_idx,e->ints,(uint32_t)e->ni,(uint32_t)e->ns)){
        g_generic_registered=1;g_launch_queued=1;send_launch();return 0;
    }
    if(dicut_tool_mode()!=0&&(e->class_idx==4||e->class_idx==5)){
        if(dicut_tool_mode()!=1||!dicut_initial_enabled()||e->class_idx!=5||!dicut_aux_name(e)||
           (e->type!=0x80005&&e->type!=0x80003)||e->ni<3||!e->ints||e->ns<0||e->ns>4096)return 12;
        aux_value *values=aux_values(e);if(!values)return 12;
        TextValue *texts=e->ns?calloc((size_t)e->ns,sizeof(*texts)):NULL;
        if(e->ns&&!texts){free(values);return 11;}
        for(int i=0;i<e->ns;i++){texts[i].length=values[i].length;texts[i].units=values[i].units;}
        uint32_t sid=context_number(c);
        int rc=dicut_event(e->type==0x80005?0x62:0x60,e->ints,(uint32_t)e->ni,texts,(uint32_t)e->ns,e->name,sid,0);
        free(texts);free(values);
        /* Only a successfully dispatched index-5 Close SET authorises finishing
         * the loop; a constructed-but-unforwarded, different or rejected event
         * never does.  The bridge only records it, it never fabricates one. */
        if(rc==0)aap_note_close_request(e->type,e->name,e->class_idx,e->ni,e->ints,e->ns);
        return rc;
    }
    uint32_t event_command=(e->ni>=3&&e->ints)?e->ints[2]:0;
    int get_save_finish=e->type==0x80005&&e->class_idx==4&&
        (event_command==0x04200004||event_command==0x0420000a||
         (native_save_enabled()&&(event_command==0x04200008||event_command==0x04200009||event_command==0x0420000b)));
    if(e->type==0x80003||get_save_finish){
        if(generic_registration(e->class_idx,e->ints,(uint32_t)e->ni,(uint32_t)e->ns)){g_generic_registered=1;send_launch();return 0;}
        if((!kana_save_enabled()&&!native_save_enabled())||e->class_idx!=4||e->ni<3||!e->ints)return 12;
        uint32_t cmd=e->ints[2],sid=(uint32_t)context_number(c);
        int native=native_save_enabled()&&(cmd==0x04200004||cmd==0x04200008||cmd==0x04200009||cmd==0x0420000a||cmd==0x0420000b);
        int native_finish=native&&(cmd==0x0420000a||cmd==0x0420000b)&&g_native_save_pending&&g_native_save_owner==sid;
        if((native&&g_kana_save_pending)||(!native&&g_native_save_pending)||
           (native&&g_native_save_pending&&g_native_save_owner!=sid))return 12;
        int save=cmd==0x04200004,finish=cmd==0x0420000a&&g_kana_save_pending&&g_kana_save_owner==sid;
        if(native){save=cmd==0x04200004||cmd==0x04200008||cmd==0x04200009;finish=native_finish;}
        if((!save&&!finish)||(native?((cmd==0x0420000a||cmd==0x0420000b)?!native_finish:0):(save&&!g_kana_baseline))){if(save&&!native){kana_save_diagnostic d={.reason=KANA_SAVE_NO_BASELINE};save_diag("save_rejected",&d,e->ni>=5?e->ints[4]:0,e->ns>0?(uint32_t)(e->ns-1)/2:0,0);}return 12;}
        aux_value *values=aux_values(e);if(!values){if(save){kana_save_diagnostic d={.reason=KANA_SAVE_INVALID};save_diag("save_rejected",&d,e->ni>=5?e->ints[4]:0,e->ns>0?(uint32_t)(e->ns-1)/2:0,0);}return 12;}
        uint32_t rewritten[5],ons=0;aux_value selected[3];const uint32_t *iv=e->ints;uint32_t ns=(uint32_t)e->ns;const aux_value *sv=values;
         if(save&&!native){kana_save_diagnostic d={0};int prepared=kana_mode_only()?kana_baseline_prepare_mode_only(g_kana_baseline,e->ints,(uint32_t)e->ni,values,ns,rewritten,selected,&ons,&d):kana_baseline_prepare_save_diagnosed(g_kana_baseline,e->ints,(uint32_t)e->ni,values,ns,rewritten,selected,&ons,&d);if(prepared<0){save_diag("save_rejected",&d,e->ni>=5?e->ints[4]:0,ns>0?(ns-1)/2:0,0);free(values);return 12;}save_diag("save_prepared",&d,e->ni>=5?e->ints[4]:0,ns>0?(ns-1)/2:0,ons==3?1:0);iv=rewritten;ns=ons;sv=selected;}
         else if(finish&&!native&&!kana_finish_allowed(e->ints,(uint32_t)e->ni,ns,1,finish)){free(values);return 12;}
         unsigned char *p=NULL,*reply=NULL;uint32_t n=0,rn=0;int rc=encode_aux(4,iv,save&&!native?5u:(uint32_t)e->ni,sv,ns,&p,&n);free(values);if(rc<0)return 11;
         rc=worker_request(native?W_NATIVE_SAVE:W_AUX_SAVE,sid,p,n,&reply,&rn);free(p);
          if(rc<0){free(reply);if(native){g_native_save_pending=0;g_native_property_pending=0;g_native_save_owner=0;}else{g_kana_save_pending=0;g_kana_save_owner=0;}return 1001;}
        IIIMCF_event ack=NULL;rc=decode_reply(reply,rn,&ack);free(reply);if(rc<0)return 1001;queue_event(ack);
           if(native){if(finish){if(cmd==0x0420000a||(cmd==0x0420000b&&!g_native_property_pending)){g_native_save_pending=0;g_native_save_owner=0;}if(cmd==0x0420000a)g_native_property_pending=0;}else{g_native_save_pending=1;g_native_save_owner=sid;if(cmd==0x04200004)g_native_property_pending=1;}}else if(save&&(ons==3||kana_mode_only())){g_kana_save_pending=1;g_kana_save_owner=sid;}else if(finish){g_kana_save_pending=0;g_kana_save_owner=0;}
        return 0;
    }
    if(e->type!=0x80005)return 12;
    if(generic_registration(e->class_idx,e->ints,(uint32_t)e->ni,(uint32_t)e->ns)){g_generic_registered=1;send_launch();return 0;}
    if(e->class_idx!=4||e->ni<3||!e->ints)return 12;
    uint32_t cmd=e->ints[2];if(cmd==1)return 0;
    if(cmd==0x04200005u||cmd==0x04200006u){if(!key_query_shape(e->ints,e->ni,e->ns,e))return 12;}
    else if(!allowed_command(cmd))return 12;
    aux_value *values=aux_values(e);if(!values)return 12;
    unsigned char *p=NULL,*reply=NULL;uint32_t n=0,rn=0;
    if(encode_aux(4,e->ints,(uint32_t)e->ni,values,(uint32_t)e->ns,&p,&n)<0){free(values);return 12;}free(values);
    int rc=worker_request(W_AUX_GET,context_number(c)==2?2:1,p,n,&reply,&rn);free(p);if(rc<0){free(reply);return 1001;}
    IIIMCF_event r=NULL;if(decode_reply(reply,rn,&r)<0){free(reply);return 1001;}free(reply);
    if(cmd==0x04200003)(void)remember_kana_baseline(r);queue_event(r);
    if(cmd==0xff200000){g_launch_queued=1;send_launch();}return 0;
}

__attribute__((constructor)) static void shim_constructor(void){
    const char *r=getenv("PAUX_PIPE_READ_PEER"),*w=getenv("PAUX_PIPE_WRITE_PEER");if(r&&w){char *a,*b;long x=strtol(r,&a,10),y=strtol(w,&b,10);if(!*a&&!*b&&x>=10&&y>=10&&x!=y){g_pipe_write=(int)x;g_pipe_read=(int)y;}}
}

#undef iiimcf_initialize
#undef iiimcf_create_handle
#undef iiimcf_destroy_handle
#undef iiimcf_create_context
#undef iiimcf_destroy_context
#undef iiimcf_create_attr
#undef iiimcf_destroy_attr
#undef iiimcf_attr_put_string_value
#undef iiimcf_attr_put_integer_value
#undef iiimcf_get_event_type
#undef iiimcf_create_seticfocus_event
#undef iiimcf_create_aux_setvalues_event
#undef iiimcf_create_aux_getvalues_event
#undef iiimcf_get_aux_event_value
#undef iiimcf_forward_event
#undef iiimcf_get_next_event
#undef iiimcf_peek_next_event
#undef iiimcf_ignore_event

IIIMF_status iiimcf_initialize(IIIMCF_attr a){int r=shim_impl_initialize(a);api_trace("iiimcf_initialize",r,0,NULL,-1);return r;}
IIIMF_status iiimcf_create_handle(IIIMCF_attr a,IIIMCF_handle *o){int r=shim_impl_create_handle(a,o);api_trace("iiimcf_create_handle",r,0,NULL,-1);return r;}
IIIMF_status iiimcf_destroy_handle(IIIMCF_handle h){int r=shim_impl_destroy_handle(h);api_trace("iiimcf_destroy_handle",r,0,NULL,-1);return r;}
IIIMF_status iiimcf_create_context(IIIMCF_handle h,IIIMCF_attr a,IIIMCF_context *o){int r=shim_impl_create_context(h,a,o);api_trace("iiimcf_create_context",r,context_number(r==0&&o?*o:NULL),NULL,-1);return r;}
IIIMF_status iiimcf_destroy_context(IIIMCF_context c){int id=context_number(c),r=shim_impl_destroy_context(c);api_trace("iiimcf_destroy_context",r,id,NULL,-1);return r;}
IIIMF_status iiimcf_create_attr(IIIMCF_attr *o){int r=shim_impl_create_attr(o);api_trace("iiimcf_create_attr",r,0,NULL,-1);return r;}
IIIMF_status iiimcf_destroy_attr(IIIMCF_attr a){int r=shim_impl_destroy_attr(a);api_trace("iiimcf_destroy_attr",r,0,NULL,-1);return r;}
IIIMF_status iiimcf_attr_put_string_value(IIIMCF_attr a,int p,const char *s){int r=shim_impl_attr_put_string_value(a,p,s);api_trace("iiimcf_attr_put_string_value",r,0,NULL,p);return r;}
IIIMF_status iiimcf_attr_put_integer_value(IIIMCF_attr a,int p,int v){int r=shim_impl_attr_put_integer_value(a,p,v);api_trace("iiimcf_attr_put_integer_value",r,0,NULL,p);return r;}
IIIMF_status iiimcf_create_seticfocus_event(IIIMCF_event *o){int r=shim_impl_create_seticfocus_event(o);api_trace("iiimcf_create_seticfocus_event",r,0,r==0&&o?*o:NULL,-1);return r;}
IIIMF_status iiimcf_create_aux_getvalues_event(const IIIMP_card16 *n,IIIMP_card32 c,int ni,const IIIMP_card32 *iv,int ns,const IIIMP_card16 **sv,IIIMCF_event *o){int r=shim_impl_create_aux_getvalues_event(n,c,ni,iv,ns,sv,o);api_trace("iiimcf_create_aux_getvalues_event",r,context_number((IIIMCF_context)g_context),r==0&&o?*o:NULL,-1);return r;}
IIIMF_status iiimcf_create_aux_setvalues_event(const IIIMP_card16 *n,IIIMP_card32 c,int ni,const IIIMP_card32 *iv,int ns,const IIIMP_card16 **sv,IIIMCF_event *o){int r=shim_impl_create_aux_setvalues_event(n,c,ni,iv,ns,sv,o);api_trace("iiimcf_create_aux_setvalues_event",r,context_number((IIIMCF_context)g_context),r==0&&o?*o:NULL,-1);return r;}
IIIMF_status iiimcf_get_aux_event_value(IIIMCF_event e,const IIIMP_card16 **n,IIIMP_card32 *c,int *ni,const IIIMP_card32 **iv,int *ns,const IIIMP_card16 ***sv){int r=shim_impl_get_aux_event_value(e,n,c,ni,iv,ns,sv);api_trace("iiimcf_get_aux_event_value",r,context_number((IIIMCF_context)g_context),e,-1);return r;}
IIIMF_status iiimcf_get_event_type(IIIMCF_event e,IIIMCF_event_type *t){int r=shim_impl_get_event_type(e,t);api_trace("iiimcf_get_event_type",r,context_number((IIIMCF_context)g_context),e,-1);return r;}
IIIMF_status iiimcf_peek_next_event(IIIMCF_context c,IIIMCF_event *o){int r=shim_impl_peek_next_event(c,o);api_trace("iiimcf_peek_next_event",r,context_number(c),r==0&&o?*o:NULL,-1);return r;}
IIIMF_status iiimcf_get_next_event(IIIMCF_context c,IIIMCF_event *o){int r=shim_impl_get_next_event(c,o);api_trace("iiimcf_get_next_event",r,context_number(c),r==0&&o?*o:NULL,-1);return r;}
IIIMF_status iiimcf_ignore_event(IIIMCF_event e){int r=shim_impl_ignore_event(e);api_trace("iiimcf_ignore_event",r,context_number((IIIMCF_context)g_context),NULL,-1);return r;}
IIIMF_status iiimcf_forward_event(IIIMCF_context c,IIIMCF_event e){int r=shim_impl_forward_event(c,e);api_trace("iiimcf_forward_event",r,context_number(c),e,-1);return r;}

/* ---------------------------------------------------------------------------
 * DicUT-only public GTK2 lifecycle bridge (explicit opt-in).
 *
 * The genuine dictionary utility keeps its process alive after the user closes
 * the primary window: its own delete-event handler only hides the window and
 * returns TRUE, so GTK's normal destroy path never runs and the installed
 * launcher keeps the shared installed-GUI flock.  A later settings launch is
 * then refused even though the user saw the window disappear.
 *
 * This bridge makes the *product's own* post-main cleanup and process exit
 * happen by asking the outer gtk_main loop (level 1) to return after a genuine
 * close of the window the user actually deleted; the widget tree is deliberately
 * left intact until the product itself tears it down after gtk_main() returns.
 * The close target is taken from the public "delete-event" emission itself, so
 * it does not depend on the order the product shows its windows (the genuine
 * tool enters gtk_main() with every toplevel still hidden).  It uses only public
 * GTK2/GLib entry points resolved at runtime, so the shim keeps no build-time
 * dependency on GTK.  It never kills a process, never destroys X resources
 * directly, never fabricates an exit status and never releases the flock itself.
 * It is enabled only when the installed launcher explicitly opts in
 * (ATOK_DICUT_EXIT_ON_CLOSE=1 together with ATOK_AUX_TOOL=DicUTAux);
 * PropertyAux and every fresh/legacy launch stay untouched and keep the
 * product's original hide behaviour.
 * --------------------------------------------------------------------------- */
typedef struct _GtkWidget GtkWidget;
typedef struct _GtkWindow GtkWindow;
typedef struct _GValue GValue;
typedef struct _GSignalInvocationHint GSignalInvocationHint;
typedef unsigned long GType;
typedef unsigned long gulong;
typedef struct GListLink { gpointer data; struct GListLink *next; struct GListLink *prev; } GListLink;
typedef void (*shim_gtk_main_t)(void);
typedef void (*shim_main_quit_t)(void);
typedef guint (*shim_main_level_t)(void);
typedef GListLink *(*shim_toplevels_t)(void);
typedef int (*shim_widget_bool_t)(GtkWidget *);
typedef GtkWidget *(*shim_transient_t)(GtkWindow *);
typedef int (*shim_window_type_t)(GtkWindow *);
typedef GType (*shim_type_t)(void);
typedef guint (*shim_signal_lookup_t)(const char *, GType);
typedef gulong (*shim_add_hook_t)(guint, guint,
        gboolean (*)(GSignalInvocationHint *, guint n_param_values,
                     const GValue *, gpointer),
        gpointer, void (*)(gpointer));
typedef guint (*shim_idle_add_t)(gboolean (*)(gpointer), gpointer);
typedef gboolean (*shim_source_remove_t)(guint);
typedef int (*shim_instance_is_a_t)(gpointer, GType);
typedef gpointer (*shim_value_object_t)(const GValue *);
typedef gulong (*shim_signal_connect_t)(gpointer, const char *, void (*)(void),
        gpointer, void (*)(gpointer, void *), int);
typedef void (*shim_handler_disconnect_t)(gpointer, gulong);
typedef void (*shim_list_free_t)(GListLink *);
typedef void (*shim_widget_hide_t)(GtkWidget *);

static shim_gtk_main_t lc_real_gtk_main;         /* RTLD_NEXT gtk_main */
static shim_main_quit_t lc_main_quit;            /* RTLD_NEXT gtk_main_quit */
static shim_main_level_t lc_main_level;          /* RTLD_NEXT gtk_main_level */
static shim_toplevels_t lc_list_toplevels;
static shim_widget_bool_t lc_widget_visible;
static shim_transient_t lc_window_transient;
static shim_window_type_t lc_window_type;
static shim_type_t lc_widget_get_type;
static shim_type_t lc_window_get_type;
static shim_instance_is_a_t lc_instance_is_a;
static shim_signal_lookup_t lc_signal_lookup;
static shim_add_hook_t lc_add_emission_hook;
static shim_idle_add_t lc_idle_add;
static shim_source_remove_t lc_source_remove;
static shim_value_object_t lc_value_get_object;
static shim_signal_connect_t lc_signal_connect;
static shim_handler_disconnect_t lc_handler_disconnect;
static shim_list_free_t lc_list_free;          /* releases the GList, never the widgets (required, never leaked) */
static shim_widget_hide_t lc_real_widget_hide; /* RTLD_NEXT gtk_widget_hide, resolved lazily */
static int lc_ready;             /* public GTK entry points + delete-event hook installed */
static int lc_failed;            /* install already failed (missing symbol); never retried */
static guint lc_idle_source;     /* pending confirmation, never a timeout */
/*
 * Invocation identity.  Every interposed gtk_main() invocation gets a fresh id
 * from a separate monotonic counter, and the id of the *innermost running*
 * invocation is kept in lc_active_loop.  lc_active_loop is saved and restored
 * around the real call, so returning from a nested loop restores the outer
 * invocation's id (a plain shared counter would leave the nested id current and
 * capture the wrong generation for a later outer delete).  Close evidence
 * records the active id at capture; when the invocation that recorded it
 * returns, the pending evidence is cancelled, so a close queued in a loop the
 * product already returned from can never finish a later, unrelated loop
 * (fixtures "reenter" and "nested-then-reenter").
 */
static unsigned long lc_loop_counter;
static unsigned long lc_active_loop;
static unsigned long lc_pending_generation;
/*
 * Close evidence.  The bridge deliberately does not scan for a "primary" at
 * gtk_main() entry: the genuine dictionary utility is created from inside its
 * main loop and calls gtk_main() while every TOPLEVEL is still hidden (VM
 * finding), so a startup scan can never arm.  Two independent, explicit forms of
 * user close are accepted instead:
 *   - the product's own "delete-event" on a qualified window (titlebar close),
 *     recorded by the public emission hook below; or
 *   - a qualified toplevel hide followed by the product's own index-5 AAP Close
 *     SET (0xff000000) successfully dispatched through its public AUX API.
 * A bare hide - including the startup hide/re-show - never finishes the loop.
 */
static int lc_pending;               /* close evidence is being confirmed in lc_pending_generation */
static GtkWidget *lc_target;         /* window whose delete-event/hide was seen, may be NULL */
static int lc_target_dead;           /* lc_target already ran its destroy signal */
static GtkWidget *lc_target_watched; /* pointer whose destroy signal is connected */
static gulong lc_target_handler;     /* its destroy handler, disconnected on switch */
static int lc_delete_authorized;     /* the user closed the window through its delete-event */
static int lc_hide_seen;             /* a qualified toplevel hide was seen */
static int lc_close_seen;            /* the product's index-5 AAP Close SET was dispatched */

#define LC_DICUT_EXIT_ON_CLOSE_ENV "ATOK_DICUT_EXIT_ON_CLOSE"

/*
 * Always-on, concise lifecycle diagnostics.  Unlike the verbose PAUX_HOOK/IPC
 * traces these are intentionally not gated on ATOK_IPC_DIAG: the installed
 * launcher runs without it, and a silent arm/quit failure is exactly what made
 * the earlier VM lock leak unobservable.  Only event names and, where useful,
 * a GTK nesting level or boolean are printed; never product text or user input,
 * and no other IPC tracing is enabled by default.
 */
static void lc_diag(const char *event) {
    (void)dprintf(STDERR_FILENO,"PAUX_BRIDGE event=dicut_close_bridge_%s\n",event);
}
static void lc_diag_level(const char *event,guint level) {
    (void)dprintf(STDERR_FILENO,"PAUX_BRIDGE event=dicut_close_bridge_%s level=%u\n",event,level);
}

static int dicut_exit_on_close(void) {
    const char *v=getenv(LC_DICUT_EXIT_ON_CLOSE_ENV);
    return v&&!strcmp(v,"1")&&dicut_tool_mode()==1;
}

/* The window a delete-event was emitted for must be a plain, currently visible,
 * non-transient GTK_WINDOW_TOPLEVEL.  Transient dialogs, popups, other window
 * kinds and already-hidden windows are ignored, so closing a modal or a popup
 * can never finish the tool. */
static int lc_qualify(GtkWidget *widget) {
    if(!widget)return 0;
    /* delete-event is a GtkWidget signal, so a defensive type check avoids an
     * invalid GtkWindow cast (and its Gtk-CRITICAL) for any other emitter. */
    if(!lc_instance_is_a((gpointer)widget,lc_window_get_type()))return 0;
    if(lc_window_type((GtkWindow *)widget)!=0)return 0;      /* GTK_WINDOW_TOPLEVEL */
    if(lc_window_transient((GtkWindow *)widget))return 0;    /* dialog/transient */
    if(!lc_widget_visible(widget))return 0;                  /* already hidden */
    return 1;
}

/* Only marks our pointer dead the moment GTK's destroy signal runs, so a later
 * idle check can never touch freed memory.  It keeps no reference and never
 * destroys anything itself. */
static void lc_on_destroy(GtkWidget *widget, gpointer data) {
    (void)data;
    if(widget&&widget==lc_target_watched){
        lc_target_watched=NULL;
        lc_target_handler=0;
        lc_target_dead=1;
        lc_target=NULL;
    }
}

/* Forward declaration: lc_note_evidence() schedules the confirmation below. */
static gboolean lc_close_check(gpointer data);

/* Drop pending close evidence and its idle source.  Called when the gtk_main()
 * invocation that recorded it returns, so a queued close can never be actioned
 * by a later, unrelated loop. */
static void lc_cancel_observation(void) {
    if(lc_idle_source){
        if(lc_source_remove)lc_source_remove(lc_idle_source);
        lc_idle_source=0;
    }
    lc_pending=0;
    lc_target=NULL;
    lc_target_dead=0;
    lc_delete_authorized=0;
    lc_hide_seen=0;
    lc_close_seen=0;
}

/* Remember the single window whose destroy must invalidate our pointer.  The
 * product keeps ownership of destruction; the bridge never destroys anything and
 * keeps at most one connection, dropping the previous one on a target switch. */
static void lc_watch_target(GtkWidget *widget) {
    if(widget!=lc_target_watched){
        if(lc_target_watched&&lc_target_handler)
            lc_handler_disconnect(lc_target_watched,lc_target_handler);
        lc_target_watched=widget;
        lc_target_handler=lc_signal_connect(widget,"destroy",
                (void (*)(void))lc_on_destroy,NULL,NULL,0);
        lc_target_dead=0;
    }
    lc_target=widget;
}

/* Record close evidence for the current outermost invocation and schedule the
 * confirmation.  Nested loops fail closed: quitting one would merely resume the
 * dialog and the product may return from it before the check runs, which would
 * let the idle see the outer level and quit the wrong loop. */
static int lc_note_evidence(void) {
    if(!lc_ready)return 0;
    guint level=lc_main_level();
    if(level!=1){lc_diag_level("blocked_nested_main",level);return 0;}
    if(!lc_pending){lc_pending=1;lc_pending_generation=lc_active_loop;}
    if(!lc_idle_source)lc_idle_source=lc_idle_add(lc_close_check,NULL);
    return 1;
}

static gboolean lc_close_check(gpointer data) {
    (void)data;
    lc_idle_source=0;
    if(!lc_ready||!lc_pending)return FALSE;
    /* The close belongs to the invocation that recorded it.  If a different
     * invocation is active now (a nested loop was entered meanwhile) quitting
     * would end the wrong loop. */
    if(lc_active_loop!=lc_pending_generation){lc_diag("blocked_loop_changed");lc_cancel_observation();return FALSE;}
    /* A delete-event is a single-use observation: consume it now so a declined
     * delete (a confirm dialog, or a window that stays visible) can never let a
     * later, unrelated programmatic hide finish the loop.  The Exit/OK path
     * needs both the qualified hide and the successfully dispatched Close SET. */
    int delete_request=lc_delete_authorized;
    lc_delete_authorized=0;
    int close_request=lc_hide_seen&&lc_close_seen;
    if(!delete_request&&!close_request){
        if(!(lc_hide_seen||lc_close_seen))lc_cancel_observation();
        return FALSE;
    }
    GtkWidget *target=lc_target;
    if(!target||lc_target_dead){
        /* The Close SET may legitimately precede the hide; otherwise there is no
         * live window to confirm, so drop everything and never action a pointer
         * the product may already have freed. */
        if(lc_close_seen&&!lc_hide_seen)return FALSE;
        lc_cancel_observation();
        return FALSE;
    }
    /* A still-visible tracked window means the close was declined (for example a
     * confirm dialog); leave the product's original behaviour untouched. */
    if(lc_widget_visible(target)){
        lc_diag("blocked_target_visible");
        if(!close_request)lc_cancel_observation();
        return FALSE;
    }
    /* Any other visible toplevel - a still-open dialog, popup or second window -
     * means the tool is not finished.  gtk_window_list_toplevels() returns a
     * caller-owned GList; release it on every branch and never touch the
     * widgets it merely points at. */
    GListLink *toplevels=lc_list_toplevels();
    int others=0;
    for(GListLink *item=toplevels;item;item=item->next){
        GtkWidget *widget=(GtkWidget *)item->data;
        if(widget&&widget!=target&&lc_widget_visible(widget)){others=1;break;}
    }
    lc_list_free(toplevels);
    if(others){
        lc_diag("blocked_other_visible");
        if(!close_request)lc_cancel_observation();
        return FALSE;
    }
    /* Never tear the product's widget tree down: that would run the product's
     * destroy handlers before its own post-gtk_main cleanup and leave its
     * global widget pointers dangling (the observed invalid unclassed pointer /
     * Gtk-CRITICAL storm).  Ask the outer main loop to return instead, so the
     * product's own code after gtk_main() cleans up its intact tree.
     *
     * Only the outermost loop may be asked: quitting a nested modal loop would
     * merely resume the dialog and not end the process, so fail closed there. */
    guint level=lc_main_level();
    if(level!=1){
        lc_diag_level("blocked_nested_main",level);
        return FALSE;
    }
    lc_cancel_observation();
    lc_diag("quit_main");
    lc_main_quit();
    return FALSE;
}

/* Emission hook on the public "delete-event" signal.  It runs before the
 * product's own handler, so the target is still visible here, and it only
 * records the widget; the actual decision is deferred to an idle callback once
 * the product has had a chance to hide it. */
static gboolean lc_delete_hook(GSignalInvocationHint *hint,guint n_param_values,
        const GValue *params,gpointer data) {
    (void)hint;(void)data;
    if(!lc_ready||!params||n_param_values<1)return 1;   /* validate the public param count */
    GtkWidget *widget=(GtkWidget *)lc_value_get_object(params);
    if(!lc_qualify(widget))return 1;
    /* A delete-event on a qualified window is the user's own titlebar close, so
     * it authorises by itself; the window's own handler hides it synchronously
     * and the confirmation only fires once every visible toplevel is gone. */
    if(lc_note_evidence())lc_delete_authorized=1;
    if(lc_delete_authorized)lc_watch_target(widget);
    return 1; /* keep the emission hook installed */
}

static int lc_install(void) {
    if(lc_ready)return 0;
    if(lc_failed)return -1;
    lc_real_gtk_main=(shim_gtk_main_t)dlsym(RTLD_NEXT,"gtk_main");
    lc_main_quit=(shim_main_quit_t)dlsym(RTLD_NEXT,"gtk_main_quit");
    lc_main_level=(shim_main_level_t)dlsym(RTLD_NEXT,"gtk_main_level");
    lc_list_toplevels=(shim_toplevels_t)dlsym(RTLD_NEXT,"gtk_window_list_toplevels");
    lc_widget_visible=(shim_widget_bool_t)dlsym(RTLD_NEXT,"gtk_widget_get_visible");
    lc_window_transient=(shim_transient_t)dlsym(RTLD_NEXT,"gtk_window_get_transient_for");
    lc_window_type=(shim_window_type_t)dlsym(RTLD_NEXT,"gtk_window_get_window_type");
    lc_widget_get_type=(shim_type_t)dlsym(RTLD_NEXT,"gtk_widget_get_type");
    lc_window_get_type=(shim_type_t)dlsym(RTLD_NEXT,"gtk_window_get_type");
    lc_instance_is_a=(shim_instance_is_a_t)dlsym(RTLD_NEXT,"g_type_check_instance_is_a");
    lc_signal_lookup=(shim_signal_lookup_t)dlsym(RTLD_NEXT,"g_signal_lookup");
    lc_add_emission_hook=(shim_add_hook_t)dlsym(RTLD_NEXT,"g_signal_add_emission_hook");
    lc_idle_add=(shim_idle_add_t)dlsym(RTLD_NEXT,"g_idle_add");
    lc_source_remove=(shim_source_remove_t)dlsym(RTLD_NEXT,"g_source_remove");
    lc_value_get_object=(shim_value_object_t)dlsym(RTLD_NEXT,"g_value_get_object");
    lc_signal_connect=(shim_signal_connect_t)dlsym(RTLD_NEXT,"g_signal_connect_data");
    lc_handler_disconnect=(shim_handler_disconnect_t)dlsym(RTLD_NEXT,"g_signal_handler_disconnect");
    lc_list_free=(shim_list_free_t)dlsym(RTLD_NEXT,"g_list_free");
    if(!lc_real_gtk_main||!lc_main_quit||!lc_main_level||!lc_list_toplevels||
       !lc_widget_visible||!lc_window_transient||!lc_window_type||!lc_widget_get_type||
       !lc_window_get_type||!lc_instance_is_a||
       !lc_signal_lookup||!lc_add_emission_hook||!lc_idle_add||!lc_source_remove||
       !lc_value_get_object||
       !lc_signal_connect||!lc_handler_disconnect||!lc_list_free){lc_failed=1;lc_diag("unavailable");return -1;}
    guint signal_id=lc_signal_lookup("delete-event",lc_widget_get_type());
    if(!signal_id||!lc_add_emission_hook(signal_id,0,lc_delete_hook,NULL,NULL)){
        lc_failed=1;lc_diag("unavailable");return -1;
    }
    lc_ready=1;
    lc_diag("ready");
    return 0;
}

/* The genuine dictionary utility announces a user close through its public AAP
 * Close notification: an index-5 (class 5) named AUX_SETVALUES of
 * ``[4,0,0xff000000,0]`` with no strings, sent after it hides the primary.
 * Established static analysis shows exactly one callsite (its OK/exit handler),
 * so only a successfully dispatched copy is accepted; a constructed-but-not-
 * forwarded event, a different command, or a rejected dispatch never authorise.
 * The bridge only observes this - it never fabricates a product notification. */
#define LC_AAP_CLOSE_COMMAND 0xff000000u
static void aap_note_close_request(uint32_t type,const IIIMP_card16 *name,uint32_t cls,
        int ni,const IIIMP_card32 *iv,int ns) {
    if(type!=0x80003||cls!=5||ni!=4||ns!=0||!iv)return;
    if(iv[0]!=4||iv[1]!=0||iv[2]!=LC_AAP_CLOSE_COMMAND||iv[3]!=0)return;
    /* Require the exact DicUT aux name (long or short form): the genuine Close
     * SET carries it, so a differently addressed event never authorises. */
    if(!name||!dicut_aux_name_ptr(name))return;
    if(!dicut_exit_on_close())return;
    if(lc_note_evidence())lc_close_seen=1;
}

/* The product's Exit action hides the primary directly, without any
 * delete-event.  Record that hide as one half of the evidence; the loop is only
 * finished once the matching Close SET has also been dispatched successfully, so
 * an ordinary or startup hide on its own never terminates the tool.  Called
 * *before* the real hide so the borrowed pointer and its destroy watch are in
 * place before the product may free the widget. */
static void lc_note_hide(GtkWidget *widget) {
    if(!lc_ready)return;
    if(lc_note_evidence()){lc_hide_seen=1;lc_watch_target(widget);}
}

/* Resolve the real gtk_widget_hide behind the interposition.  RTLD_DEFAULT must
 * never be used: it would resolve back to this definition and recurse.  The
 * no-load handle fallback and the loud diagnostic make a missing symbol visible
 * instead of silently swallowing the product's hide. */
static shim_widget_hide_t lc_resolve_widget_hide(void) {
    shim_widget_hide_t fn=(shim_widget_hide_t)dlsym(RTLD_NEXT,"gtk_widget_hide");
    if(!fn){
        void *gtk=dlopen("libgtk-x11-2.0.so.0",RTLD_LAZY|RTLD_NOLOAD);
        if(gtk)fn=(shim_widget_hide_t)dlsym(gtk,"gtk_widget_hide");
        if(!fn)lc_diag("hide_symbol_unavailable");
    }
    return fn;
}

/* Interposed public gtk_widget_hide().  When the opt-in is absent this is a pure
 * pass-through and the qualification is skipped. */
void gtk_widget_hide(GtkWidget *widget) {
    if(!lc_real_widget_hide)lc_real_widget_hide=lc_resolve_widget_hide();
    /* Qualification must be evaluated while the window is still visible, and the
     * candidate is recorded (with its destroy watch) *before* the real hide: the
     * product's hide handler may destroy/finalize the widget, so touching it
     * afterwards would be a use-after-free.  The public destroy signal then
     * clears the borrowed pointer and the confirmation refuses to action it. */
    if(widget&&lc_real_widget_hide&&dicut_exit_on_close()&&lc_install()==0&&lc_qualify(widget))
        lc_note_hide(widget);
    if(lc_real_widget_hide)lc_real_widget_hide(widget);
}

/* Interposed public entry point.  When the opt-in is absent or another tool is
 * selected this is a pure pass-through. */
void gtk_main(void) {
    if(dicut_exit_on_close())lc_install();
    if(!lc_real_gtk_main)lc_real_gtk_main=(shim_gtk_main_t)dlsym(RTLD_NEXT,"gtk_main");
    /* Save/restore the active invocation id so returning from a nested loop
     * restores the outer one; a shared counter alone would leave the nested id
     * current and later capture the wrong generation in the still-running outer
     * loop (fixture "nested-then-reenter"). */
    unsigned long previous_active=lc_active_loop;
    unsigned long invocation=++lc_loop_counter;
    lc_active_loop=invocation;
    if(lc_real_gtk_main)lc_real_gtk_main();
    lc_active_loop=previous_active;
    /* This invocation has returned.  Evidence recorded inside it must not be
     * actioned by a later, unrelated loop (fixtures "reenter",
     * "nested-then-reenter"). */
    if(lc_ready&&lc_pending&&lc_pending_generation==invocation)lc_cancel_observation();
}
