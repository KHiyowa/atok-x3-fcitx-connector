/* End-to-end type-26 RAWDIC batching through the real le_host.c boundary.
 * Adapted (outside the repository) from
 * investigation/atok-type26-correction-span-20261110-05/synthetic/
 * test_current_span_cache_host.c to the CURRENT working-tree API
 * (host_current_span_resource_scope instead of host_current_span_cache_scope).
 * Adds a normal (non-correction) dictionary-authorization case at the end. */
#define _GNU_SOURCE
#include "../../src/host/le_host.c"
#include "../../src/worker/worker_dictionary.c"
#include "../../src/ipc/wire.h"
#include <assert.h>
/* Minimal replacements for the local-FOP/native-store backends that are not
 * linked into this synthetic host-boundary fixture. */
iml_methods_t _iml_methods;
iml_methods_wrapper_t _iml_methods_wrapper;
int host_native_mode(void){return 0;}
void *host_file_function(const char *name){(void)name;return NULL;}

static unsigned host_batches, cleanup_calls, readonly_active, readonly_begins, readonly_ends;
static int fail_readonly_begin;
static int requested_counts[64];
static int requested_types[64][RAWDIC_BATCH_KEYS];
static int requested_keys[64][RAWDIC_BATCH_KEYS];
static int force_one_recursive_split;
static int force_decode_error;
static int require_base_per_request;
static int reply_ints[5+4*RAWDIC_BATCH_KEYS];
static IMText reply_strings[RAWDIC_BATCH_KEYS+2];
static IMAuxDrawCallbackStruct reply;
static UTFCHAR audio_cmw[3];
static uint32_t sent_type;
static unsigned char sent_payload[65536];
static uint32_t sent_length;
static void *cleanup(iml_session session);
/* methods is process-global in the host. Keep its backing table alive across
 * run_* fixture boundaries instead of pointing it at a stack local. */
static if_methods_t fake_methods;

static void install_methods(void (*send)(iml_session,IMInputEvent *))
{
    memset(&fake_methods,0,sizeof fake_methods);
    fake_methods.if_SendEvent=send;
    methods=&fake_methods;
    callbacks.iml_delete=cleanup;
}

static void send_event(iml_session session,IMInputEvent *event)
{
    assert(session==&sessions[0].le&&event->type==IM_EventAuxGet);
    IMAuxDrawCallbackStruct *request=event->auxget.fromaux;
    assert(request&&request->aux_index==1&&request->count_integer_values>=7);
    assert(!strcmp(request->aux_name,"jp.co.justsystem.atokx3.BasicAux"));
    const int *in=request->integer_values;
    assert(in[0]==request->count_integer_values&&in[1]==request->count_string_values);
    assert((uint32_t)in[2]==0x8c200011u&&in[3]!=0&&request->count_string_values==1);
    assert(in[4]>=1&&(unsigned)in[4]<=RAWDIC_BATCH_KEYS);
    int has_base=0;
    for(int i=0;i<in[4];i++) {
        assert(host_batches<64);
        requested_types[host_batches][i]=in[5+2*i];
        requested_keys[host_batches][i]=in[6+2*i];
        for(int j=0;j<i;j++)
            assert(in[5+2*j]!=in[5+2*i]||in[6+2*j]!=in[6+2*i]);
        if((uint32_t)in[5+2*i]==4u&&(uint32_t)in[6+2*i]==0u) {
            assert(i==0);has_base=1;
        }
    }
    /* The real le_host.c correction-scope admission contract requires BASE on
     * every request while the correction resource scope is active. */
    assert(!require_base_per_request||has_base);
    requested_counts[host_batches]=in[4];
    ++host_batches;
    int count=in[4],ni=5+4*count,ns=count+2;
    reply_ints[0]=ni;reply_ints[1]=ns;reply_ints[2]=(int)0x8c300011u;
    reply_ints[3]=0;reply_ints[4]=count;
    reply_strings[0]=request->string_values[0];
    for(int i=0;i<count;i++) {
        int off=5+4*i;
        reply_ints[off]=in[5+2*i];reply_ints[off+1]=in[6+2*i];
        reply_ints[off+2]=0;reply_ints[off+3]=1;
        reply_strings[i+1]=(IMText){.encoding=UTF16_CODESET};
        if((uint32_t)in[5+2*i]==3u) {
            audio_cmw[0]=0x1000;audio_cmw[1]=0x1001;audio_cmw[2]=0x1000;
            reply_ints[off+2]=16;
            reply_strings[i+1]=(IMText){.encoding=UTF16_CODESET,.char_length=3,
                                        .text.utf_chars=audio_cmw};
        }
    }
    reply_strings[count+1]=(IMText){.encoding=UTF16_CODESET};
    reply=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,ni,
        reply_ints,ns,reply_strings};
    event->auxget.toaux=&reply;
}
static void *cleanup(iml_session session)
{ assert(session==&sessions[0].le);++cleanup_calls;return NULL; }
int host_readonly_begin(uint32_t command)
{ assert(command==0x8c200011u&&!readonly_active);++readonly_begins;if(fail_readonly_begin)return -1;readonly_active=1;return 0; }
int host_readonly_end(void)
{ assert(readonly_active);readonly_active=0;++readonly_ends;return 0; }
static int valid_text(const atok_text *text)
{ return text&&text->data&&text->length>0; }
static int text_equal(const atok_text *a,const atok_text *b)
{ return a&&b&&a->length==b->length&&(!a->length||!memcmp(a->data,b->data,a->length*sizeof(UTFCHAR))); }
static int copy_text(const atok_text *source,atok_text *copy)
{
    if(!source||!copy||!source->data||!source->length)return -1;
    copy->data=calloc(source->length+1,sizeof(UTFCHAR));if(!copy->data)return -1;
    memcpy(copy->data,source->data,source->length*sizeof(UTFCHAR));copy->length=source->length;return 0;
}
static size_t put_text(unsigned char *out,const UTFCHAR *text,size_t length)
{
    uint32_t n=(uint32_t)length;out[0]=n>>24;out[1]=n>>16;out[2]=n>>8;out[3]=n;
    for(size_t i=0;i<length;i++){out[4+2*i]=(unsigned char)(text[i]>>8);out[5+2*i]=(unsigned char)text[i];}
    return 4+2*length;
}
static uint64_t state_hash(const atok_adapter *adapter)
{ (void)adapter;return 0x45a19u; }
static uint32_t request_id(void){return 77;}
static int diag_disabled(void){return 0;}
static int audio_enabled,audio_calls;
static char audio_dictionary_id[32];
static uint32_t audio_key,audio_format;static size_t audio_length;
static int send_audio(uint32_t session,const char *id,uint32_t key,uint32_t format,
                      const unsigned char *data,size_t length)
{
    (void)session;(void)data;
    ++audio_calls;audio_key=key;audio_format=format;audio_length=length;
    snprintf(audio_dictionary_id,sizeof audio_dictionary_id,"%s",id?id:"");
    return audio_enabled?0:-1;
}
static int read_title(atok_text *name,const atok_text *path)
{ (void)name;(void)path;return 0; }
static int decode_rawdic(const uint32_t *ints,size_t ni,const aux_value *values,size_t ns,
                         const uint16_t *path,size_t path_length,const rawdic_key *expected,
                         size_t count,size_t max_bytes,rawdic_result *out)
{
    if(force_decode_error)return -1;
    if(force_one_recursive_split&&count==RAWDIC_BATCH_KEYS) {
        force_one_recursive_split=0;
        return RAWDIC_LIMIT;
    }
    return rawdic_decode_reply(ints,ni,values,ns,path,path_length,expected,count,max_bytes,out);
}
static void send_message(uint32_t type,uint32_t session,const void *payload,uint32_t length)
{
    assert(session==7&&length<=sizeof sent_payload);
    sent_type=type;sent_length=length;memcpy(sent_payload,payload,length);
}
static uint32_t get_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static size_t skip_text(const unsigned char *p,size_t offset)
{ return offset+4+2*(size_t)get_u32(p+offset); }

static void run_case(size_t image_count,int force_split,int fail_decode)
{
    require_base_per_request=1;
    force_decode_error=fail_decode;
    host_batches=cleanup_calls=readonly_active=readonly_begins=readonly_ends=0;
    memset(requested_counts,0,sizeof(requested_counts));
    memset(requested_types,0,sizeof(requested_types));memset(requested_keys,0,sizeof(requested_keys));
    sent_type=sent_length=0;force_one_recursive_split=force_split;
    install_methods(send_event);
    host_session *s=&sessions[0];*s=(host_session){0};s->id=7;
    atok_adapter_init(&s->ui,NULL,NULL);
    UTFCHAR *preedit=calloc(5,sizeof(*preedit));assert(preedit);
    UTFCHAR *heading=calloc(5,sizeof(*heading));assert(heading);
    UTFCHAR *prefix=calloc(3,sizeof(*prefix));assert(prefix);
    preedit[0]='a';preedit[1]='b';preedit[2]='c';preedit[3]='d';
    heading[0]='a';heading[1]='b';heading[2]='c';heading[3]='x';
    prefix[0]='a';prefix[1]='b';
    uint32_t *feedback=calloc(5,sizeof(*feedback));assert(feedback);
    feedback[0]=feedback[1]=1;feedback[2]=feedback[3]=2;
    UTFCHAR *name=calloc(2,sizeof(*name));assert(name);name[0]='D';
    UTFCHAR *path=calloc(3,sizeof(*path));assert(path);path[0]='/';path[1]='d';
    assert(image_count<=16);
    size_t body_capacity=image_count*32u+1u;
    char *markup=calloc(body_capacity,1);assert(markup);size_t markup_length=0;
    for(size_t i=0;i<image_count;i++) {
        int n=snprintf(markup+markup_length,body_capacity-markup_length,"<IMG source=%zu />",10u+i);
        assert(n>0&&(size_t)n<body_capacity-markup_length);markup_length+=(size_t)n;
    }
    size_t body_length=markup_length;
    UTFCHAR *body=calloc(body_length+1,sizeof(*body));assert(body);
    for(size_t i=0;i<body_length;i++)body[i]=(unsigned char)markup[i];
    s->ui.focused=1;s->ui.visible=0;s->ui.preedit=(atok_text){preedit,4};
    s->ui.preedit_feedback=feedback;s->ui.electronic_count=1;s->ui.electronic_selected=0;
    s->ui.electronic_raw_enabled[0]=1;s->ui.electronic_names[0]=(atok_text){name,1};
    s->ui.electronic_paths[0]=(atok_text){path,2};s->ui.electronic_heading=(atok_text){heading,4};
    s->ui.electronic_lookup_prefix=(atok_text){prefix,2};s->ui.electronic_body=(atok_text){body,body_length};
    s->ui.electronic_metadata_revision=10;s->ui.electronic_body_revision=20;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    assert(atok_adapter_current_span_cache_fresh(&s->ui,0));
    worker_dictionary_ops ops={0};
    ops.detail_state_hash=state_hash;ops.valid_text=valid_text;ops.text_equal=text_equal;
    ops.copy_text=copy_text;ops.decode_rawdic=decode_rawdic;ops.request_id=request_id;
    ops.diag_enabled=diag_disabled;ops.put_text=put_text;ops.send_message=send_message;
    ops.send_audio_chunks=send_audio;ops.read_title=read_title;
    dictionary_identity_capture(worker_dictionary_identity_slot(s),
        &s->ui.electronic_paths[0],1,state_hash(&s->ui),1,&ops);
    int result=worker_dictionary_current_span_cache_reply(s,&ops);
    if(fail_decode) {
        assert(result<0&&sent_type==0&&sent_length==0);
        assert(host_batches==1&&cleanup_calls==1&&readonly_begins==1&&
               readonly_ends==1&&!readonly_active);
        assert(current_span_scope_id==0&&current_span_resource_scope_id==0);
        assert(!atok_adapter_current_span_cache_fresh(&s->ui,0));
        atok_adapter_destroy(&s->ui);free(markup);return;
    }
    fprintf(stderr,"CASE images=%zu split=%d batches=%u result=%d sent=%u len=%u\n",
            image_count,force_split,host_batches,result,sent_type,sent_length);
    assert(result==0&&sent_type==W_CURRENT_SPAN_CACHE_REPLY);
    size_t expected_batches=(1u+(image_count>7?(image_count-7+6)/7:0u))+
        (force_split?2u:0u);
    assert(host_batches==expected_batches&&cleanup_calls==host_batches&&
           readonly_begins==host_batches&&readonly_ends==host_batches&&!readonly_active);
    size_t resource_batch_start=0;
    size_t previous_image=10;
    for(size_t b=resource_batch_start;b<host_batches;b++) {
        assert(requested_counts[b]>=1&&(unsigned)requested_counts[b]<=RAWDIC_BATCH_KEYS);
        if(force_split&&b==resource_batch_start)continue; /* forced-limit parent request */
        int base_count=0;
        for(int i=0;i<requested_counts[b];i++) {
            int type=requested_types[b][i],key=requested_keys[b][i];
            if(type==4&&key==0) {++base_count;assert(i==0);}
            else {assert(type==3&&key>=10&&key<(int)(10+image_count));
                assert((size_t)key>=previous_image);previous_image=(size_t)key+1;}
        }
        assert(base_count==1);
    }
    size_t offset=4;offset=skip_text(sent_payload,offset);
    assert(get_u32(sent_payload+offset)==1);offset+=4;
    offset=skip_text(sent_payload,offset);offset=skip_text(sent_payload,offset);
    offset=skip_text(sent_payload,offset);
    uint32_t resources=get_u32(sent_payload+offset);offset+=4;assert(resources==image_count+1);
    int base_seen=0;size_t next_image=10;
    for(uint32_t i=0;i<resources;i++) {
        uint32_t type=get_u32(sent_payload+offset);offset+=4;
        uint32_t key=get_u32(sent_payload+offset);offset+=4;
        (void)get_u32(sent_payload+offset);offset+=4;
        offset=skip_text(sent_payload,offset);
        uint32_t bytes=get_u32(sent_payload+offset);offset+=4+bytes;
        if(type==4&&key==0){assert(!base_seen&&i==0);base_seen=1;}
        else {assert(type==3&&key==next_image++);}
    }
    assert(base_seen&&offset==sent_length&&next_image==10+image_count);
    atok_adapter_destroy(&s->ui);free(markup);
}

static void run_audio_case(void)
{
    require_base_per_request=1;
    force_decode_error=0;
    host_batches=cleanup_calls=readonly_active=readonly_begins=readonly_ends=0;
    audio_enabled=1;audio_calls=0;audio_key=0;audio_format=0;audio_length=0;
    audio_dictionary_id[0]=0;
    sent_type=sent_length=0;force_one_recursive_split=0;
    install_methods(send_event);
    host_session *s=&sessions[0];*s=(host_session){0};s->id=7;
    atok_adapter_init(&s->ui,NULL,NULL);
    const char *markup="<SOUND source=77 />";
    size_t blen=strlen(markup);
    UTFCHAR *preedit=calloc(5,sizeof(*preedit));UTFCHAR *heading=calloc(5,sizeof(*heading));
    UTFCHAR *prefix=calloc(3,sizeof(*prefix));UTFCHAR *name=calloc(2,sizeof(*name));
    UTFCHAR *path=calloc(3,sizeof(*path));UTFCHAR *body=calloc(blen+1,sizeof(*body));
    uint32_t *feedback=calloc(5,sizeof(*feedback));
    assert(preedit&&heading&&prefix&&name&&path&&body&&feedback);
    preedit[0]='a';preedit[1]='b';preedit[2]='c';preedit[3]='d';
    heading[0]='a';heading[1]='b';heading[2]='c';heading[3]='x';
    prefix[0]='a';prefix[1]='b';feedback[0]=feedback[1]=1;feedback[2]=feedback[3]=2;
    name[0]='D';path[0]='/';path[1]='d';
    for(size_t i=0;i<blen;i++)body[i]=(unsigned char)markup[i];
    s->ui.focused=1;s->ui.visible=0;s->ui.preedit=(atok_text){preedit,4};
    s->ui.preedit_feedback=feedback;s->ui.electronic_count=1;s->ui.electronic_selected=0;
    s->ui.electronic_raw_enabled[0]=1;s->ui.electronic_names[0]=(atok_text){name,1};
    s->ui.electronic_paths[0]=(atok_text){path,2};s->ui.electronic_heading=(atok_text){heading,4};
    s->ui.electronic_lookup_prefix=(atok_text){prefix,2};s->ui.electronic_body=(atok_text){body,blen};
    s->ui.electronic_metadata_revision=10;s->ui.electronic_body_revision=20;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    worker_dictionary_ops ops={0};
    ops.detail_state_hash=state_hash;ops.valid_text=valid_text;ops.text_equal=text_equal;
    ops.copy_text=copy_text;ops.decode_rawdic=decode_rawdic;ops.request_id=request_id;
    ops.diag_enabled=diag_disabled;ops.put_text=put_text;ops.send_message=send_message;
    ops.send_audio_chunks=send_audio;ops.read_title=read_title;
    dictionary_identity_capture(worker_dictionary_identity_slot(s),
        &s->ui.electronic_paths[0],1,state_hash(&s->ui),1,&ops);
    int result=worker_dictionary_current_span_cache_reply(s,&ops);
    fprintf(stderr,"AUDIO_CASE result=%d sent=%u batches=%u audio_calls=%d key=%u format=%u len=%zu\n",
            result,sent_type,host_batches,audio_calls,audio_key,audio_format,audio_length);
    assert(result==0&&sent_type==W_CURRENT_SPAN_CACHE_REPLY);
    assert(audio_calls==1&&audio_key==77&&audio_format==16&&audio_length==1);
    assert(!strcmp(audio_dictionary_id,"electronic:0"));
    size_t offset=4;offset=skip_text(sent_payload,offset);
    assert(get_u32(sent_payload+offset)==1);offset+=4;
    offset=skip_text(sent_payload,offset);offset=skip_text(sent_payload,offset);
    offset=skip_text(sent_payload,offset);
    assert(get_u32(sent_payload+offset)==2);offset+=4;
    assert(get_u32(sent_payload+offset)==4&&get_u32(sent_payload+offset+4)==0);
    offset+=12;offset=skip_text(sent_payload,offset);
    assert(get_u32(sent_payload+offset)==0);offset+=4;
    assert(get_u32(sent_payload+offset)==3&&get_u32(sent_payload+offset+4)==77&&
           get_u32(sent_payload+offset+8)==16);
    offset+=12;offset=skip_text(sent_payload,offset);
    assert(get_u32(sent_payload+offset)==0);offset+=4;
    assert(offset==sent_length);
    atok_adapter_destroy(&s->ui);
}

/* The q19 and q21 worker paths call append_raw_resources() with no span scope. The
 * newly installed global resource scope must not block its first fetch. */
static void run_normal_worker_path_case(void)
{
    require_base_per_request=1;
    host_batches=cleanup_calls=readonly_active=readonly_begins=readonly_ends=0;
    sent_type=sent_length=0;force_one_recursive_split=0;
    install_methods(send_event);
    host_session *s=&sessions[0];*s=(host_session){0};s->id=7;
    atok_adapter_init(&s->ui,NULL,NULL);
    s->ui.focused=1;s->ui.visible=1;s->ui.total=1;s->ui.ordinal=1;
    s->ui.page_count=1;s->ui.page_ordinal=1;s->ui.page_start=0;
    s->ui.electronic_count=1;s->ui.electronic_selected=0;
    s->ui.electronic_raw_enabled[0]=1;
    const char *markup="<IMG source=10 />";
    size_t blen=strlen(markup);
    UTFCHAR path[]={'/','d'};UTFCHAR *body=calloc(blen+1,sizeof(*body));
    assert(body);for(size_t i=0;i<blen;i++)body[i]=(unsigned char)markup[i];
    atok_text path_text={path,2},body_text={body,blen};
    unsigned char payload[65536];size_t length=0,budget=96u*1024u,batch_calls=0,audio_total=0;
    worker_dictionary_ops ops={0};
    ops.detail_state_hash=state_hash;ops.valid_text=valid_text;ops.text_equal=text_equal;
    ops.copy_text=copy_text;ops.decode_rawdic=decode_rawdic;ops.request_id=request_id;
    ops.diag_enabled=diag_disabled;ops.put_text=put_text;ops.send_message=send_message;
    ops.send_audio_chunks=send_audio;
    int rc=append_raw_resources(&ops,7,&path_text,&body_text,payload,&length,&budget,
                                &s->ui,state_hash(&s->ui),&batch_calls,"electronic:0",&audio_total,0,
                                NULL,NULL);
    fprintf(stderr,"NORMAL_WORKER_PATH rc=%d batches=%u length=%zu\n",rc,host_batches,length);
    assert(rc==0&&host_batches==1&&current_span_resource_scope_id==0&&
           current_span_scope_id==0);
    atok_adapter_destroy(&s->ui);free(body);
}

/* Normal (q19/q21) resource requests retain the existing host authorization
 * path and do not install the correction-only scope. */
static void run_normal_dictionary_authorization_case(void)
{
    require_base_per_request=1;
    install_methods(send_event);
    host_session *s=&sessions[0];*s=(host_session){0};s->id=7;
    atok_adapter_init(&s->ui,NULL,NULL);
    s->ui.focused=1;s->ui.visible=1;s->ui.total=1;s->ui.ordinal=1;
    s->ui.page_count=1;s->ui.page_ordinal=1;s->ui.page_start=0;
    UTFCHAR path[]={'/','d'};
    IMText text={.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=path};
    int values[]={7,1,(int)0x8c200011u,42,1,4,0};
    IMAuxDrawCallbackStruct *out=NULL;
    host_batches=cleanup_calls=readonly_active=readonly_begins=readonly_ends=0;
    int rc=host_aux_get(7,1,7,values,1,&text,&out);
    fprintf(stderr,"NORMAL_AUTH rc=%d sent=%d\n",rc,(int)host_batches);
    assert(rc==0);
    host_aux_get_done(7);
    atok_adapter_destroy(&s->ui);
}

static void run_correction_capture_contract(void)
{
    host_session *s=&sessions[0];*s=(host_session){0};s->id=7;
    atok_adapter_init(&s->ui,NULL,NULL);
    UTFCHAR *preedit=calloc(4,sizeof(*preedit)),*heading=calloc(4,sizeof(*heading));
    UTFCHAR *prefix=calloc(3,sizeof(*prefix)),*body=calloc(2,sizeof(*body));
    UTFCHAR *path=calloc(3,sizeof(*path));uint32_t *feedback=calloc(4,sizeof(*feedback));
    assert(preedit&&heading&&prefix&&body&&path&&feedback);
    preedit[0]='a';preedit[1]='b';preedit[2]='c';heading[0]='a';heading[1]='x';
    prefix[0]='a';prefix[1]='b';body[0]='B';path[0]='/';path[1]='d';
    feedback[0]=feedback[1]=1;feedback[2]=2;
    s->ui.focused=1;s->ui.preedit=(atok_text){preedit,3};
    s->ui.preedit_feedback=feedback;s->ui.caret=1;
    s->ui.electronic_count=1;s->ui.electronic_selected=0;
    s->ui.electronic_raw_enabled[0]=1;
    s->ui.electronic_paths[0]=(atok_text){path,2};
    s->ui.electronic_heading=(atok_text){heading,2};
    s->ui.electronic_lookup_prefix=(atok_text){prefix,2};
    s->ui.electronic_body=(atok_text){body,1};
    s->ui.electronic_metadata_revision=10;s->ui.electronic_body_revision=20;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    host_correction_capture c={0};
    /* Empty prefix is valid when the heading independently matches the
     * reverse span; capture must still bind and verify the input state. */
    s->ui.electronic_lookup_prefix.length=0;
    heading[1]='b';
    assert(host_correction_capture_begin(s,&c)==0);
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_EXACT);
    s->ui.electronic_body.data[0]='X';
    assert(host_correction_verify(s,&c,0)!=HOST_CORRECTION_EXACT);
    s->ui.electronic_body.data[0]='B';
    host_correction_abort(s,&c);
    heading[1]='x';
    s->ui.electronic_lookup_prefix.length=2;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    s->ui.visible=1;
    assert(host_correction_capture_begin(s,&c)<0);
    s->ui.visible=0;
    s->ui.focused=0;
    assert(host_correction_capture_begin(s,&c)<0);
    s->ui.focused=1;
    host_session copied_session=*s;
    host_correction_capture copied_capture={0};
    assert(host_correction_capture_begin(&copied_session,&copied_capture)<0);
    assert(host_correction_capture_begin(s,&c)==0);
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_EXACT);
    assert(c.preedit.data!=s->ui.preedit.data&&c.original_body.data!=s->ui.electronic_body.data);
    s->ui.preedit.data[0]='z';
    assert(c.preedit.data[0]=='a');
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_INPUT_UNPROVEN);
    s->ui.preedit.data[0]='a';
    /* Revisions may advance during selection/restoration, but must never
       move backwards. Keep all captured display/input evidence unchanged. */
    s->ui.electronic_metadata_revision++;
    s->ui.electronic_body_revision++;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_EXACT);
    s->ui.electronic_metadata_revision-=2;
    s->ui.electronic_body_revision-=2;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_INPUT_UNPROVEN);
    s->ui.electronic_metadata_revision++;
    s->ui.electronic_body_revision++;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_EXACT);
    UTFCHAR *candidate=calloc(2,sizeof(*candidate));assert(candidate);candidate[0]='x';
    s->ui.candidates[0]=(atok_text){.data=candidate,.length=1};
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_DETAIL_ONLY);
    free(candidate);s->ui.candidates[0]=(atok_text){0};
    /* A LE slot rotation is not a provider identity change. */
    UTFCHAR *rotated_path=calloc(3,sizeof(*rotated_path));assert(rotated_path);
    rotated_path[0]='/';rotated_path[1]='d';
    s->ui.electronic_count=2;s->ui.electronic_selected=1;
    s->ui.electronic_raw_enabled[0]=1;s->ui.electronic_raw_enabled[1]=1;
    s->ui.electronic_paths[1]=(atok_text){rotated_path,2};
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_EXACT);
    free(rotated_path);s->ui.electronic_paths[1]=(atok_text){0};
    s->ui.electronic_raw_enabled[0]=1;s->ui.electronic_count=1;s->ui.electronic_selected=0;
    s->ui.electronic_metadata_revision++;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_EXACT);
    s->ui.electronic_body_revision++;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_EXACT);
    s->ui.electronic_metadata_revision-=2;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_INPUT_UNPROVEN);
    s->ui.electronic_metadata_revision+=2;
    s->ui.electronic_body_revision-=2;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_INPUT_UNPROVEN);
    s->ui.electronic_body_revision+=2;
    s->ui.electronic_heading.data[0]='z';
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_DETAIL_ONLY);
    s->ui.electronic_heading.data[0]='a';
    s->ui.electronic_paths[0].data[1]='x';
    s->ui.visible=1;s->ui.electronic_raw_enabled[0]=0;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_INPUT_UNPROVEN);
    s->ui.visible=0;s->ui.electronic_raw_enabled[0]=1;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_INPUT_UNPROVEN);
    s->ui.electronic_paths[0].data[1]='d';
    s->ui.electronic_raw_enabled[0]=0;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_DETAIL_ONLY);
    s->ui.electronic_raw_enabled[0]=1;
    s->ui.visible=1;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_DETAIL_ONLY);
    s->ui.visible=0;
    s->ui.electronic_count=0;
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_INPUT_UNPROVEN);
    s->ui.electronic_count=1;
    assert(host_correction_verify(s,&c,1)==HOST_CORRECTION_OUTPUT_SEEN);
    host_session other=*s;other.id=8;
    assert(host_correction_verify(&other,&c,0)==HOST_CORRECTION_ERROR);
    other=*s;
    assert(host_correction_verify(&other,&c,0)==HOST_CORRECTION_ERROR);
    s->ui.electronic_key_granted=1;
    host_correction_abort(s,&c);host_correction_abort(s,&c);
    /* Abort clears only its stale capture; a newer KEY grant must survive. */
    assert(s->ui.electronic_key_granted);
    s->ui.electronic_key_granted=0;
    host_correction_clear(&c);host_correction_clear(&c);
    assert(host_correction_verify(s,&c,0)==HOST_CORRECTION_ERROR);

    /* Reject malformed UTF-16 at capture instead of retaining an unsafe path. */
    path[0]=0xd800;
    host_correction_capture invalid={0};
    assert(host_correction_capture_begin(s,&invalid)<0);
    host_correction_clear(&invalid);
    path[0]='/';s->ui.electronic_count=HOST_CORRECTION_MAX_DICTS+1;
    assert(host_correction_capture_begin(s,&invalid)<0);
    s->ui.electronic_count=HOST_CORRECTION_MAX_DICTS;s->ui.electronic_selected=HOST_CORRECTION_MAX_DICTS;
    assert(host_correction_capture_begin(s,&invalid)<0);
    s->ui.electronic_selected=0;
    s->ui.electronic_count=1;s->ui.electronic_paths[0].data=NULL;
    assert(host_correction_capture_begin(s,&invalid)<0);
    s->ui.electronic_paths[0]=(atok_text){path,2};
    s->ui.electronic_count=2;s->ui.electronic_raw_enabled[1]=1;
    UTFCHAR *duplicate_path=calloc(3,sizeof(*duplicate_path));assert(duplicate_path);
    duplicate_path[0]='/';duplicate_path[1]='d';
    s->ui.electronic_paths[1]=(atok_text){duplicate_path,2};
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    assert(host_correction_capture_begin(s,&invalid)==0);
    assert(invalid.allowed_count==1);
    host_correction_clear(&invalid);
    s->ui.electronic_count=1;s->ui.electronic_raw_enabled[1]=0;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    s->ui.electronic_lookup_prefix.data[0]='x';
    assert(host_correction_capture_begin(s,&invalid)<0);
    s->ui.electronic_lookup_prefix.data[0]='a';
    s->ui.electronic_lookup_prefix.length=3;
    assert(host_correction_capture_begin(s,&invalid)<0);
    s->ui.electronic_lookup_prefix.length=2;
    s->ui.electronic_lookup_prefix.length=1;
    s->ui.electronic_lookup_prefix.data[1]='b';
    assert(host_correction_capture_begin(s,&invalid)==0);
    host_correction_clear(&invalid);
    s->ui.electronic_lookup_prefix.length=2;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    assert(atok_adapter_current_span_cache_fresh(&s->ui,0));
    s->ui.preedit.data[0]=0xd83d;s->ui.preedit.data[1]=0xde00;
    s->ui.preedit_feedback[0]=1;s->ui.preedit_feedback[1]=2;
    s->ui.preedit_feedback[2]=2;
    s->ui.electronic_lookup_prefix.length=1;
    assert(host_correction_capture_begin(s,&invalid)<0);
    s->ui.preedit.data[0]='a';s->ui.preedit.data[1]='b';
    s->ui.preedit_feedback[0]=s->ui.preedit_feedback[1]=1;
    s->ui.electronic_lookup_prefix.length=2;
    s->ui.preedit_feedback[1]=2;s->ui.preedit_feedback[2]=2;
    s->ui.electronic_lookup_prefix.data[2]='c';
    s->ui.electronic_lookup_prefix.length=3;
    s->ui.preedit_feedback[1]=1;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    assert(atok_adapter_current_span_cache_fresh(&s->ui,0));
    assert(host_correction_capture_begin(s,&invalid)<0);
    s->ui.electronic_lookup_prefix.length=2;
    s->ui.preedit_feedback[1]=2;
    s->ui.electronic_lookup_prefix.length=1;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    assert(atok_adapter_current_span_cache_fresh(&s->ui,0));
    s->ui.electronic_body.data=NULL;
    assert(host_correction_capture_begin(s,&invalid)<0);
    host_correction_abort(s,&invalid);host_correction_abort(s,&invalid);
    assert(s->ui.electronic_key_granted);
    s->ui.electronic_key_granted=0;
    s->ui.electronic_body.data=body;
    s->ui.preedit_feedback[1]=2;s->ui.preedit_feedback[2]=1;
    s->ui.electronic_lookup_prefix.length=1;
    atok_adapter_key_transaction_begin(&s->ui);s->ui.electronic_key_observed=7;
    atok_adapter_key_transaction_finish(&s->ui,1);
    assert(atok_adapter_current_span_cache_fresh(&s->ui,0));
    assert(host_correction_capture_begin(s,&invalid)<0);
    atok_adapter_destroy(&s->ui);
}

/* RED safety probe for the real host select boundary. The fake LE changes
 * adapter-owned input state while servicing the fixed select AUX. The host
 * currently returns success without proving that the in-flight input was
 * preserved; q26 must not publish a reply on that basis. */
static unsigned select_mutation;
static unsigned select_event_calls;
static void mutating_select_event(iml_session session,IMInputEvent *event)
{
    ++select_event_calls;
    host_session *s=&sessions[0];
    assert(session==&s->le&&event->type==IM_EventAux);
    IMAuxDrawCallbackStruct *aux=event->aux.aux;
    assert(aux&&aux->aux_index==1&&aux->count_integer_values==5);
    assert((uint32_t)aux->integer_values[2]==0x8c000002u);
    switch(select_mutation) {
    case 1: s->ui.preedit.data[0]='z'; break;
    case 2: s->ui.preedit_feedback[0]=2; break;
    case 3: s->ui.electronic_heading.data[0]='z'; break;
    case 4: s->ui.electronic_lookup_prefix.data[0]='z'; break;
    case 5: s->ui.electronic_body.data[0]='z'; break;
    case 6: s->ui.caret++; break;
    case 7: s->ui.focused=0; break;
    case 8: s->ui.page_count=1; break;
    default: assert(0);
    }
}
static void run_select_mutation_probe(unsigned mutation)
{
    install_methods(mutating_select_event);
    host_session *s=&sessions[0];*s=(host_session){0};s->id=7;
    atok_adapter_init(&s->ui,NULL,NULL);
    UTFCHAR *preedit=calloc(3,sizeof(*preedit)),*heading=calloc(3,sizeof(*heading));
    UTFCHAR *prefix=calloc(2,sizeof(*prefix)),*body=calloc(2,sizeof(*body));
    UTFCHAR path[]={'/','d'};
    uint32_t *feedback=calloc(2,sizeof(*feedback));
    assert(preedit&&heading&&prefix&&body&&feedback);
    preedit[0]='a';preedit[1]='b';heading[0]='a';heading[1]='x';
    prefix[0]='a';body[0]='B';feedback[0]=1;feedback[1]=2;
    s->ui.focused=1;s->ui.visible=0;s->ui.preedit=(atok_text){preedit,2};
    s->ui.preedit_feedback=feedback;s->ui.caret=1;
    s->ui.electronic_heading=(atok_text){heading,2};
    s->ui.electronic_lookup_prefix=(atok_text){prefix,1};
    s->ui.electronic_body=(atok_text){body,1};
    s->ui.electronic_count=1;s->ui.electronic_selected=0;
    IMText target={.encoding=UTF16_CODESET,.char_length=2,.text.utf_chars=path};
    host_current_span_scope(7,1);
    host_current_span_resource_scope(7,&target,1);
    select_mutation=mutation;
    select_event_calls=0;
    int rc=host_basic_dictionary_select(7,0,91,0,&target);
    host_current_span_scope(7,0);
    host_current_span_resource_scope(0,NULL,0);
    const UTFCHAR before_preedit[]={'a','b'},before_heading[]={'a','x'};
    const UTFCHAR before_prefix[]={'a'},before_body[]={'B'};
    const UTFCHAR *before[4]={before_preedit,before_heading,before_prefix,before_body};
    const size_t lengths[4]={2,2,1,1};
    const atok_text *after[4]={&s->ui.preedit,&s->ui.electronic_heading,
        &s->ui.electronic_lookup_prefix,&s->ui.electronic_body};
    int unchanged=rc<0&&select_event_calls>0&&s->ui.focused&&s->ui.caret==1&&
        !s->ui.visible&&!s->ui.total&&!s->ui.ordinal&&!s->ui.page_count&&
        !s->ui.page_ordinal&&!s->ui.page_start;
    for(int i=0;i<4;i++)
        unchanged &= after[i]->length==lengths[i]&&after[i]->data&&
            !memcmp(after[i]->data,before[i],lengths[i]*sizeof(UTFCHAR));
    unchanged &= s->ui.preedit_feedback &&
        s->ui.preedit_feedback[0]==1&&s->ui.preedit_feedback[1]==2;
    atok_adapter_destroy(&s->ui);
    if(!unchanged) {
        fprintf(stderr,"RED host-select mutation=%u rc=%d: no complete input-state proof/restore\n",
                mutation,rc);
        exit(1);
    }
}

int main(int argc,char **argv)
{
    const char *which=argc>1?argv[1]:"all";
    if(!strcmp(which,"nested-resource-prebegin-failure")) {
        UTFCHAR path_units[]={'/','d'};
        atok_text path={path_units,2};
        rawdic_key key={4,0};
        rawdic_result decoded={0};
        atok_adapter adapter={0};
        worker_dictionary_ops ops={0};
        ops.detail_state_hash=state_hash;
        ops.request_id=request_id;
        dictionary_query_begin();
        assert(fetch_raw_resource_batch(&ops,7,&path,&key,1,0,&adapter,
                                        state_hash(&adapter)+1,1024,&decoded)<0);
        assert(worker_dictionary_query_active());
        fail_readonly_begin=1;
        assert(fetch_raw_resource_batch(&ops,7,&path,&key,1,0,&adapter,
                                        state_hash(&adapter),1024,&decoded)<0);
        assert(worker_dictionary_query_active());
        fail_readonly_begin=0;
        dictionary_query_end();
        assert(!worker_dictionary_query_active());
        puts("PASS nested resource prebegin failure");
        return 0;
    }
    if(!strcmp(which,"select-mutations")) {
        for(unsigned i=1;i<=8;i++)run_select_mutation_probe(i);
        puts("PASS host select mutation proof");
        return 0;
    }
    if(!strncmp(which,"select-mutation-",16)) {
        unsigned mutation=(unsigned)strtoul(which+16,NULL,10);
        if(mutation<1||mutation>8)return 2;
        run_select_mutation_probe(mutation);
        puts("PASS host select mutation proof");
        return 0;
    }
    if(!strcmp(which,"normal")) { run_normal_dictionary_authorization_case(); return 0; }
    if(!strcmp(which,"correction-capture")) {
        run_correction_capture_contract();puts("PASS correction capture contract");return 0;
    }
    if(!strcmp(which,"normal-worker")) { run_normal_worker_path_case(); puts("PASS normal worker resource path"); return 0; }
    if(!strcmp(which,"fixture-lifetime")) {
        run_case(7,0,0);
        run_audio_case();
        run_normal_worker_path_case();
        run_normal_dictionary_authorization_case();
        run_correction_capture_contract();
        assert(methods==&fake_methods);
        puts("PASS fixture methods lifetime across sequential runs");
        return 0;
    }
    if(!strcmp(which,"split")) { run_case(14,1,0); puts("PASS recursive split"); return 0; }
    if(!strcmp(which,"audio")) { run_audio_case(); puts("PASS audio resource fetch"); return 0; }
    if(!strcmp(which,"all")) {
        run_case(7,0,0);   /* 8 total keys */
        run_case(14,0,0);  /* 15 total keys */
        run_case(15,0,0);  /* 16 total keys: exact old overflow boundary */
        run_case(16,0,0);  /* 17 total keys: multiple BASE-bearing batches */
        run_case(14,1,0);  /* recursive split: BASE on each child request */
        run_case(7,0,1);   /* failed decode: cleanup and no partial reply */
        run_audio_case();  /* sound chunks and dictionary/resource identity */
        run_normal_worker_path_case();
        run_normal_dictionary_authorization_case();
        run_correction_capture_contract();
        puts("PASS type-26 resources: batches, split, audio, cleanup and normal auth");
    }
    return 0;
}
