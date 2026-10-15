/* Run with a fresh isolated real worker socket, without launching product GUI. */
#define SHIM_KANA_MAIN mock_kana_main
#include "test_shim_kana.c"

static int real_read(create_aux_fn create,forward_fn forward,next_fn next,
                     aux_value_fn value,ignore_event_fn ignore,IIIMCF_context context,
                     const IIIMP_card16 *expected){
    const IIIMP_card16 *keys[]={section,canonical_key};
    IIIMP_card32 request[]={5,2,0x04200003,1,1};IIIMCF_event event=NULL;
    if(create(NULL,4,5,request,2,keys,&event)||forward(context,event))return -1;
    ignore(event);event=NULL;if(next(context,&event))return -1;
    IIIMP_card32 cls;int ni,ns;const IIIMP_card32 *iv;const IIIMP_card16 **sv;
    int rc=value(event,NULL,&cls,&ni,&iv,&ns,&sv);
    if(!rc)rc=cls!=4||ni!=7||ns!=3||iv[2]!=0x04300003||iv[3]!=1||iv[4]!=1||iv[5]!=0||iv[6]!=1||
        memcmp(sv[0],section,sizeof(section))||memcmp(sv[1],canonical_key,sizeof(canonical_key))||
        memcmp(sv[2],expected,(units(expected)+1)*sizeof(*expected));
    ignore(event);return rc?-1:0;
}

int main(void){
    alarm(20);
    if(!getenv("PAUX_WORKER_SOCKET")||!getenv("PAUX_PIPE_READ_PEER")||!getenv("PAUX_PIPE_WRITE_PEER"))return 2;
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    void *lib=dlopen("./libiiimcf.so.3",RTLD_NOW|RTLD_GLOBAL);if(!lib){fprintf(stderr,"%s\n",dlerror());return 2;}
    LOAD(create_handle,create_handle_fn);LOAD(create_context,create_context_fn);LOAD(create_attr,create_attr_fn);
    LOAD(create_aux_getvalues_event,create_aux_fn);LOAD(forward_event,forward_fn);LOAD(get_next_event,next_fn);
    LOAD(get_aux_event_value,aux_value_fn);LOAD(ignore_event,ignore_event_fn);
    IIIMF_status (*destroy_handle)(IIIMCF_handle)=dlsym(lib,"iiimcf_destroy_handle");if(!destroy_handle)return 2;
    IIIMCF_attr attr=NULL;IIIMCF_handle handle=NULL;IIIMCF_context context=NULL;
    if(create_attr(&attr)||create_handle(attr,&handle)||create_context(handle,attr,&context)||!watched)return 3;
    for(unsigned i=0;i<2;i++){IIIMCF_event event=NULL;if(get_next_event(context,&event))return 3;ignore_event(event);}
    if(real_read(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,ignore_event,context,roman))return 4;
    const IIIMP_card16 *save[]={section,canonical_key,kana};
    IIIMP_card32 saved[]={5,3,0x04200004,30,1},finished[]={4,0,0x0420000a,0};
    if(native_get_save(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,
                       ignore_event,context,saved,5,save,3))return 5;
    const IIIMP_card16 *noop[]={section,canonical_key,roman};
    if(pipe_round(0x04200004,31,1,noop,3)||
       native_get_save(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,
                       ignore_event,context,finished,4,NULL,0))return 6;
    if(real_read(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,ignore_event,context,kana))return 7;
    /* Restore only this test's fresh store, with genuine LE replies again. */
    if(native_get_save(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,
                       ignore_event,context,saved,5,noop,3)||
       native_get_save(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,
                       ignore_event,context,finished,4,NULL,0))return 8;
    if(real_read(create_aux_getvalues_event,forward_event,get_next_event,get_aux_event_value,ignore_event,context,roman))return 9;
    if(destroy_handle(handle))return 10;
    dlclose(lib);
    puts("PASS GTK2 shim native GET Save/Finish + pipe no-op -> real LE readback kana -> restore roman; no product GUI");
    return 0;
}
