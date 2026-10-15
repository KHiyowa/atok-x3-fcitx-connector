/* Reuse ABI declarations and transport helpers, not the read-only test main. */
#define main readonly_contract_main
#include "test_shim_contract.c"
#undef main

static const IIIMP_card16 section[]={0x5165,0x529b,0x30fb,0x5909,0x63db,0};
static const IIIMP_card16 canonical_key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9,0};
static const IIIMP_card16 roman[]={0xff32,0x6f22,0}, kana[]={0x30ab,0x30ca,0x6f22,0};
static const IIIMP_card16 other_key[]={'f','i','x','t','u','r','e',0}, original[]={'o','l','d',0}, changed[]={'n','e','w',0};
static int routed_service_mode;
static size_t units(const IIIMP_card16 *s){size_t n=0;while(s[n])++n;return n;}
static size_t wire_text(unsigned char *p,const IIIMP_card16 *s){size_t n=units(s);putbe(p,(uint32_t)n);for(size_t i=0;i<n;i++){p[4+2*i]=s[i]>>8;p[5+2*i]=s[i];}return 4+2*n;}
static int native_get_save(create_aux_fn create,forward_fn forward,next_fn next,
                           aux_value_fn value,ignore_event_fn ignore,IIIMCF_context context,
                           IIIMP_card32 *iv,int ni,const IIIMP_card16 **texts,int ns){
    IIIMCF_event event=NULL;
    if(create(NULL,4,ni,iv,ns,texts,&event)||forward(context,event))return -1;
    ignore(event);event=NULL;if(next(context,&event))return -1;
    IIIMP_card32 cls;int rni,rns;const IIIMP_card32 *riv;const IIIMP_card16 **rsv;
    int rc=value(event,NULL,&cls,&rni,&riv,&rns,&rsv);
    if(!rc)rc=cls!=4||rni!=6||rns!=0||riv[2]!=iv[2]+0x100000||riv[3]!=iv[3]||riv[4]!=1||riv[5]!=0;
    ignore(event);return rc?-1:0;
}

static void *kana_worker(void *unused){
    (void)unused;
    int listener=socket(AF_UNIX,SOCK_STREAM,0);
    struct sockaddr_un address={.sun_family=AF_UNIX};
    strncpy(address.sun_path,getenv("PAUX_WORKER_SOCKET"),sizeof(address.sun_path)-1);
    if(listener<0||bind(listener,(struct sockaddr*)&address,sizeof(address))||chmod(address.sun_path,0600)||listen(listener,1))return (void*)1;
    server_fd=accept(listener,NULL,NULL);close(listener);if(server_fd<0)return (void*)1;
    for(unsigned round=0;round<5;round++){
        uint32_t type,id,sid,n;unsigned char *p=NULL;
        if(recv_req(&type,&id,&sid,&p,&n)||sid!=1)return (void*)1;
        uint32_t expected_type=round==0?(routed_service_mode?1u:10u):round==1?8u:9u;
        if(type!=expected_type){
            fprintf(stderr,"wrong endpoint request type: expected=%u got=%u\n",expected_type,type);
            unsigned char error[4];putbe(error,1);send_msg(104,id,sid,error,4);send_msg(105,id,sid,error,4);
            free(p);return (void*)1;
        }
        unsigned char reply[512];size_t size=0;
        if(round){
            uint32_t command=getbe(p+20),token=getbe(p+24);
            if(round==1){
                if(command!=0x04200003||getbe(p+28)!=2){free(p);return (void*)1;}
                uint32_t values[]={4,7,5,7,5,0x04300003,token,1,0,2};
                for(unsigned i=0;i<10;i++)putbe(reply+4*i,values[i]);size=40;
                const IIIMP_card16 *texts[]={section,canonical_key,roman,other_key,original};
                for(unsigned i=0;i<5;i++)size+=wire_text(reply+size,texts[i]);
            }else{
                uint32_t expected=round==4?0x0420000a:0x04200004;
                if(command!=expected||getbe(p+4)!=(round==4?4:5)||getbe(p+8)!=(round==2?3:round==3?1:0)) {free(p);return (void*)1;}
                if(round!=4&&getbe(p+28)!=(round==2?1:0)){free(p);return (void*)1;}
                if(round==2){
                    unsigned char want[256];size_t len=0;
                    const IIIMP_card16 *texts[]={section,canonical_key,kana};
                    for(unsigned i=0;i<3;i++)len+=wire_text(want+len,texts[i]);
                    if(n!=32+len||memcmp(p+32,want,len)){free(p);return (void*)1;}
                }
                uint32_t values[]={4,6,0,6,0,expected+0x100000,token,1,0};
                for(unsigned i=0;i<9;i++)putbe(reply+4*i,values[i]);size=36;
            }
            if(send_msg(106,id,sid,reply,(uint32_t)size)){free(p);return (void*)1;}
        }
        unsigned char done[4]={0};if(send_msg(105,id,sid,done,4)){free(p);return (void*)1;}free(p);
    }
    return NULL;
}

static int pipe_round(uint32_t command,uint32_t token,unsigned pairs,const IIIMP_card16 **texts,unsigned ns){
    unsigned ni=command==0x0420000a?4:5;
    unsigned char request[1024]={0};size_t size=128+4*ni;
    uint32_t values[]={ni,ns,command,token,pairs};
    for(unsigned i=0;i<ni;i++)putle(request+128+4*i,values[i]);
    for(unsigned i=0;i<ns;i++)for(size_t j=0;j<=units(texts[i]);j++){request[size++]=texts[i][j];request[size++]=texts[i][j]>>8;}
    putle(request,0x12345678);putle(request+4,0x41545832);putle(request+8,128);
    putle(request+16,0x10000);putle(request+20,0x10000);putle(request+24,1);
    putle(request+28,4);putle(request+32,1);putle(request+36,2);putle(request+40,0x62);
    putle(request+44,(uint32_t)size-128);putle(request+48,ni);putle(request+52,ns);
    if(all(4,request,size,1)||!watched(&watch_channel,1,NULL))return -1;
    unsigned char header[128],body[256];
    if(all(3,header,128,0))return -1;
    uint32_t bytes=getle(header+44);if(bytes>sizeof(body)||all(3,body,bytes,0))return -1;
    return getle(header+40)==0x63&&getle(header+48)==6&&getle(header+52)==0&&bytes==24&&getle(body+8)==command+0x100000&&getle(body+12)==token&&getle(body+16)==1&&getle(body+20)==0?0:-1;
}

#ifndef SHIM_KANA_MAIN
#define SHIM_KANA_MAIN main
#endif
int SHIM_KANA_MAIN(void){
    alarm(15);setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    const char *only=getenv("ATOK_TEST_MODE_ONLY");int mode_only=only&&!strcmp(only,"1");
    if(mode_only)setenv("ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY","1",1);
    else unsetenv("ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY");
    char directory[]="/tmp/opencode/paux-kana-XXXXXX";if(!mkdtemp(directory)||chmod(directory,0700))return 2;
    char sock[108];snprintf(sock,sizeof(sock),"%s/worker.sock",directory);setenv("PAUX_WORKER_SOCKET",sock,1);
    const char *routed=getenv("ATOK_TEST_ROUTED_GUI");routed_service_mode=routed&&!strcmp(routed,"1");
    if(routed_service_mode)setenv("ATOK_AUX_SOCKET",sock,1);else unsetenv("ATOK_AUX_SOCKET");
    pthread_t thread;if(pthread_create(&thread,NULL,kana_worker,NULL))return 2;usleep(100000);
    void *lib=dlopen("./libiiimcf.so.3",RTLD_NOW|RTLD_GLOBAL);if(!lib)return 2;
    LOAD(create_handle,create_handle_fn);LOAD(create_context,create_context_fn);LOAD(create_attr,create_attr_fn);
    LOAD(create_aux_getvalues_event,create_aux_fn);LOAD(forward_event,forward_fn);LOAD(get_next_event,next_fn);LOAD(ignore_event,ignore_event_fn);
    LOAD(get_aux_event_value,aux_value_fn);
    IIIMCF_attr attr=NULL;IIIMCF_handle handle=NULL;IIIMCF_context context=NULL;
    if(create_attr(&attr)||create_handle(attr,&handle)||create_context(handle,attr,&context)||!watched)return 3;
    for(unsigned i=0;i<2;i++){IIIMCF_event startup=NULL;if(get_next_event(context,&startup))return 3;ignore_event(startup);}
    const IIIMP_card16 *keys[]={section,canonical_key,other_key};
    IIIMP_card32 get[]={5,3,0x04200003,1,2};IIIMCF_event event=NULL;
    if(create_aux_getvalues_event(NULL,4,5,get,3,keys,&event)||forward_event(context,event))return 4;ignore_event(event);
    if(get_next_event(context,&event))return 4;ignore_event(event);
    const IIIMP_card16 *bad[]={section,canonical_key,kana,other_key,changed};
    IIIMP_card32 save[]={5,5,0x04200004,30,2};
    if(!mode_only){
        if(create_aux_getvalues_event(NULL,4,5,save,5,bad,&event)||forward_event(context,event)==0)return 5;ignore_event(event);
        struct pollfd denied={.fd=server_fd,.events=POLLIN};if(poll(&denied,1,100)!=0)return 5;
    }
    const IIIMP_card16 *draft[]={section,canonical_key,kana,other_key,original};
    if(mode_only)draft[4]=changed; /* Only mode may reach the worker, despite this change. */
    const char *get_save=getenv("ATOK_TEST_GET_SAVE");int native_get=get_save&&!strcmp(get_save,"1");
    if(native_get){
        if(native_get_save(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,
                           ignore_event,context,save,5,draft,5))return 6;
    }else if(pipe_round(0x04200004,30,2,draft,5))return 6;
    /* Compare against the captured initial baseline: unchanged bulk is a real no-op. */
    const IIIMP_card16 *unchanged[]={section,canonical_key,roman,other_key,original};
    if(pipe_round(0x04200004,31,2,unchanged,5))return 7;
    if(native_get){
        IIIMP_card32 finish[]={4,0,0x0420000a,0};
        if(native_get_save(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,
                           ignore_event,context,finish,4,NULL,0))return 7;
    }else if(pipe_round(0x0420000a,0,0,NULL,0))return 7;
    void *result=NULL;pthread_join(thread,&result);if(result)return 8;
    close(server_fd);dlclose(lib);unlink(sock);rmdir(directory);
    puts("PASS opt-in shim native pipe bulk Save -> scalar/no-op -> genuine routed Finish ACK; other changes rejected");return 0;
}
