#define _GNU_SOURCE
#include "worker_dictionary.h"
#include "atok_adapter.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int host_native_mode(void){return 0;}
static host_session *identity_session;
host_session *host_slot(int i){return i==0?identity_session:NULL;}
void host_current_span_scope(uint32_t id,int a){(void)id;(void)a;}
void host_current_span_resource_scope(uint32_t id,const IMText *p,int a){(void)id;(void)p;(void)a;}
int host_basic_dictionary_prepare(uint32_t a,uint32_t b,uint32_t c){(void)a;(void)b;(void)c;return -1;}
int host_basic_dictionary_select(uint32_t a,uint32_t b,uint32_t c,int d,IMText *e){(void)a;(void)b;(void)c;(void)d;(void)e;return -1;}
int host_basic_dictionary_availability(uint32_t a,uint32_t b,uint32_t c,IMAuxDrawCallbackStruct **d){(void)a;(void)b;(void)c;(void)d;return -1;}
int host_basic_dictionary_search(uint32_t a,uint32_t b,uint32_t c,IMText *d){(void)a;(void)b;(void)c;(void)d;return -1;}
static int raw_values[9];
static IMText raw_strings[3];
static IMAuxDrawCallbackStruct raw_reply;
int host_aux_get(uint32_t a,int b,int c,const int *d,int e,IMText *f,IMAuxDrawCallbackStruct **g)
{
    if(a!=7||b!=1||c!=7||!d||d[4]!=1||d[5]!=4||d[6]!=0||e!=1||
       !f||f[0].encoding!=UTF16_CODESET||!g)return -1;
    raw_values[0]=9;raw_values[1]=1;raw_values[2]=(int)0x8c300011u;raw_values[3]=d[3];
    raw_values[4]=1;raw_values[5]=4;raw_values[6]=0;raw_values[7]=0;raw_values[8]=1;
    raw_strings[0]=f[0];raw_strings[1]=(IMText){.encoding=UTF16_CODESET};
    raw_strings[2]=(IMText){.encoding=UTF16_CODESET};
    raw_reply=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,9,raw_values,3,raw_strings};
    *g=&raw_reply;return 0;
}
void host_aux_get_done(uint32_t a){(void)a;}
int host_readonly_begin(uint32_t a){return a==0x8c200011u?0:-1;}
int host_readonly_end(void){return 0;}
void rawdic_result_free(rawdic_result *r)
{if(!r)return;for(size_t i=0;i<r->count;i++){free(r->items[i].text);free(r->items[i].data);}free(r->items);*r=(rawdic_result){0};}
int dicset_profile_edict_value(const dicset_profile *p,const char *k,const char **f,const char **n){(void)p;(void)k;(void)f;(void)n;return -1;}
void dicset_profile_free(dicset_profile *p){(void)p;}
void wire_put(unsigned char *p,uint32_t v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}

#include "worker_dictionary.c"

static int valid_text(const atok_text *t){
    if(!t||t->length>32768||(t->length&&!t->data))return 0;
    for(size_t i=0;i<t->length;i++){uint32_t c=t->data[i];if(!c)return 0;
        if(c>=0xd800&&c<=0xdbff){if(++i>=t->length||t->data[i]<0xdc00||t->data[i]>0xdfff)return 0;}
        else if(c>=0xdc00&&c<=0xdfff)return 0;}
    return 1;
}
static int text_equal(const atok_text *a,const atok_text *b){return a&&b&&a->length==b->length&&(!a->length||!memcmp(a->data,b->data,a->length*sizeof(UTFCHAR)));}
static uint64_t detail_hash(const atok_adapter *a){(void)a;return UINT64_C(1);}
static int diag_disabled(void){return 0;}
static uint32_t request_id(void){static uint32_t id=1;return id++;}
static int send_audio(uint32_t s,const char *d,uint32_t k,uint32_t f,const unsigned char *p,size_t n)
{(void)s;(void)d;(void)k;(void)f;(void)p;(void)n;return 0;}
static int copy_text(const atok_text *s,atok_text *d){if(!s||!d||!valid_text(s))return -1;d->data=calloc(s->length+1,sizeof(UTFCHAR));if(!d->data)return -1;if(s->length)memcpy(d->data,s->data,s->length*sizeof(UTFCHAR));d->length=s->length;return 0;}
static int read_title(atok_text *n,const atok_text *p){(void)n;(void)p;return 0;}
static int read_profile_fail(dicset_profile **p,int native){(void)native;*p=NULL;return -1;}
static int decode_base(const uint32_t *ints,size_t ni,const aux_value *values,size_t ns,
    const uint16_t *path,size_t path_length,const rawdic_key *keys,size_t count,
    size_t budget,rawdic_result *out)
{
    (void)values;(void)ns;(void)path;(void)path_length;(void)budget;
    if(!ints||ni!=9||count!=1||keys[0].type!=4||keys[0].key!=0)return -1;
    out->items=calloc(1,sizeof(*out->items));if(!out->items)return -1;
    out->count=1;out->items[0].key=keys[0];return 0;
}
static char *utf8_from_units(const UTFCHAR *s,size_t n)
{char *p=malloc(n+1);if(!p)return NULL;for(size_t i=0;i<n;i++){if(s[i]>0x7f){free(p);return NULL;}p[i]=(char)s[i];}p[n]=0;return p;}
static size_t put_text(unsigned char *o,const UTFCHAR *t,size_t n){o[0]=n>>24;o[1]=n>>16;o[2]=n>>8;o[3]=n;for(size_t i=0;i<n;i++){o[4+2*i]=t[i]>>8;o[5+2*i]=(unsigned char)t[i];}return 4+2*n;}
static unsigned char sent[4096];static uint32_t sent_type,sent_length;
static void send_message(uint32_t t,uint32_t s,const void *p,uint32_t n){(void)s;sent_type=t;sent_length=n;memcpy(sent,p,n);}
static uint32_t u32(const unsigned char *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}

static void own(atok_text *t,const UTFCHAR *d,size_t n){t->data=calloc(n+1,sizeof(UTFCHAR));assert(t->data);memcpy(t->data,d,n*sizeof(UTFCHAR));t->length=n;}

int main(void)
{
    host_session s={0};s.id=7;atok_adapter *a=&s.ui;atok_adapter_init(a,NULL,&s);
    identity_session=&s;
    a->focused=1;
    own(&a->preedit,(const UTFCHAR[]){'c'},1);
    a->preedit_feedback=calloc(2,sizeof(uint32_t));a->preedit_feedback[0]=1;
    a->preedit_feedback[1]=0; /* a two-unit preedit is needed below */
    /* Build a valid 1*2 shape: c (reverse), x (underline). */
    a->preedit.data[0]='c';a->preedit.data[1]='x';a->preedit.length=2;
    a->preedit_feedback[0]=1;a->preedit_feedback[1]=2;
    a->electronic_count=3;a->electronic_selected=1;
    for(int i=0;i<3;i++)a->electronic_raw_enabled[i]=1;
    own(&a->electronic_names[0],(const UTFCHAR[]){'A'},1);
    own(&a->electronic_names[1],(const UTFCHAR[]){'B'},1);
    own(&a->electronic_names[2],(const UTFCHAR[]){'C'},1);
    own(&a->electronic_paths[0],(const UTFCHAR[]){'/','a'},2);
    own(&a->electronic_paths[1],(const UTFCHAR[]){'/','b'},2);
    own(&a->electronic_paths[2],(const UTFCHAR[]){'/','c'},2);
    own(&a->electronic_heading,(const UTFCHAR[]){'c'},1);
    own(&a->electronic_lookup_prefix,(const UTFCHAR[]){'c'},1);
    own(&a->electronic_body,(const UTFCHAR[]){'B','O','D','Y'},4);
    a->electronic_metadata_revision=5;a->electronic_body_revision=9;

    /* Query19/configured order: /b is public electronic:0, /a is electronic:1. */
    atok_text configured[2]={{a->electronic_paths[1].data,2},{a->electronic_paths[0].data,2}};
    worker_dictionary_ops seed={0};seed.valid_text=valid_text;
    dictionary_identity_capture(0,configured,2,7,3,&seed);
    int expected=worker_dictionary_identity_index(0,&a->electronic_paths[1]);
    assert(expected==0);

    worker_dictionary_ops ops={0};ops.valid_text=valid_text;ops.text_equal=text_equal;ops.copy_text=copy_text;
    ops.read_title=read_title;ops.put_text=put_text;ops.send_message=send_message;
    ops.read_profile=read_profile_fail;ops.utf8_from_units=utf8_from_units;
    ops.decode_rawdic=decode_base;ops.detail_state_hash=detail_hash;
    ops.diag_enabled=diag_disabled;ops.send_audio_chunks=send_audio;ops.request_id=request_id;

    /* A current metadata path absent from the published {A,B} identity set
       must fail closed rather than aliasing A's electronic:0 fallback ID. */
    a->electronic_selected=2;
    atok_adapter_key_transaction_begin(a);a->electronic_key_observed=7;atok_adapter_key_transaction_finish(a,1);
    sent_type=sent_length=0;
    assert(worker_dictionary_current_span_cache_reply(&s,&ops)==-2);
    assert(sent_type==0);

    /* With no published identity snapshot, notification order remains the
       legitimate fallback (and the old two-item identity case remains below). */
    worker_dictionary_identity_clear(0);
    atok_adapter_key_transaction_begin(a);a->electronic_key_observed=7;atok_adapter_key_transaction_finish(a,1);
    assert(worker_dictionary_current_span_cache_reply(&s,&ops)==0);
    size_t off=4;off+=4+2*u32(sent+off);off+=4;uint32_t idlen=u32(sent+off);
    char id[64]={0};for(uint32_t i=0;i<idlen&&i<63;i++)id[i]=(char)sent[off+5+2*i];
    assert(!strcmp(id,"electronic:2"));

    /* Restore the selected published path and verify configured identity. */
    a->electronic_selected=1;
    configured[0]=(atok_text){a->electronic_paths[1].data,2};
    configured[1]=(atok_text){a->electronic_paths[0].data,2};
    dictionary_identity_capture(0,configured,2,7,3,&seed);
    atok_adapter_key_transaction_begin(a);a->electronic_key_observed=7;atok_adapter_key_transaction_finish(a,1);
    sent_type=sent_length=0;
    int rc=worker_dictionary_current_span_cache_reply(&s,&ops);
    off=4;off+=4+2*u32(sent+off);off+=4;idlen=u32(sent+off);
    memset(id,0,sizeof id);for(uint32_t i=0;i<idlen&&i<63;i++)id[i]=(char)sent[off+5+2*i];
    assert(rc==0&&sent_type==W_CURRENT_SPAN_CACHE_REPLY);
    assert(idlen==12&&!strcmp(id,"electronic:0"));

    for(int i=0;i<3;i++){free(a->electronic_names[i].data);a->electronic_names[i]=(atok_text){0};
        free(a->electronic_paths[i].data);a->electronic_paths[i]=(atok_text){0};}
    free(a->electronic_heading.data);a->electronic_heading=(atok_text){0};
    free(a->electronic_lookup_prefix.data);a->electronic_lookup_prefix=(atok_text){0};
    free(a->electronic_body.data);a->electronic_body=(atok_text){0};
    a->electronic_count=0;a->electronic_selected=-1;
    atok_adapter_destroy(a);
    puts("PASS current-span identity, unknown-path fail-closed, and absent-snapshot fallback");
    return 0;
}
