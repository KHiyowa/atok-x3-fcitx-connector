#include "worker_dictionary.h"
#include "atok_adapter.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Stubs for unrelated worker entry points pulled in by worker_dictionary.c. */
int host_native_mode(void){return 0;}
host_session *host_slot(int i){(void)i;return NULL;}
void host_current_span_scope(uint32_t id,int a){(void)id;(void)a;}
void host_current_span_resource_scope(uint32_t id,const IMText *p,int a){(void)id;(void)p;(void)a;}
int host_basic_dictionary_prepare(uint32_t a,uint32_t b,uint32_t c){(void)a;(void)b;(void)c;return -1;}
int host_basic_dictionary_select(uint32_t a,uint32_t b,uint32_t c,int d,IMText *e){(void)a;(void)b;(void)c;(void)d;(void)e;return -1;}
int host_basic_dictionary_availability(uint32_t a,uint32_t b,uint32_t c,IMAuxDrawCallbackStruct **d){(void)a;(void)b;(void)c;(void)d;return -1;}
int host_basic_dictionary_search(uint32_t a,uint32_t b,uint32_t c,IMText *d){(void)a;(void)b;(void)c;(void)d;return -1;}
int host_aux_get(uint32_t a,int b,int c,const int *d,int e,IMText *f,IMAuxDrawCallbackStruct **g){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;return -1;}
void host_aux_get_done(uint32_t a){(void)a;}
int host_readonly_begin(uint32_t a){(void)a;return -1;}
int host_readonly_end(void){return -1;}
void rawdic_result_free(rawdic_result *r){(void)r;}
int dicset_profile_edict_value(const dicset_profile *p,const char *k,const char **f,const char **n){(void)p;(void)k;(void)f;(void)n;return -1;}
void dicset_profile_free(dicset_profile *p){(void)p;}
void wire_put(unsigned char *p,uint32_t v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}

static int valid_text(const atok_text *t){
    if(!t||t->length>32768||(t->length&&!t->data))return 0;
    for(size_t i=0;i<t->length;i++){
        uint32_t c=t->data[i];
        if(!c)return 0;
        if(c>=0xd800&&c<=0xdbff){if(++i>=t->length||t->data[i]<0xdc00||t->data[i]>0xdfff)return 0;}
        else if(c>=0xdc00&&c<=0xdfff)return 0;
    }
    return 1;
}
static int text_equal(const atok_text *a,const atok_text *b){
    return a&&b&&a->length==b->length&&(!a->length||!memcmp(a->data,b->data,a->length*sizeof(UTFCHAR)));
}
static int copy_text(const atok_text *s,atok_text *d){
    if(!s||!d||!valid_text(s))return -1;
    d->data=calloc(s->length+1,sizeof(UTFCHAR));if(!d->data)return -1;
    if(s->length)memcpy(d->data,s->data,s->length*sizeof(UTFCHAR));
    d->length=s->length;return 0;
}
static int read_title(atok_text *n,const atok_text *p){(void)n;(void)p;return 0;}
static size_t put_text(unsigned char *o,const UTFCHAR *t,size_t n){
    o[0]=n>>24;o[1]=n>>16;o[2]=n>>8;o[3]=n;
    for(size_t i=0;i<n;i++){o[4+2*i]=t[i]>>8;o[5+2*i]=(unsigned char)t[i];}
    return 4+2*n;
}
static uint32_t sent_type,sent_length;
static void send_message(uint32_t t,uint32_t s,const void *p,uint32_t n){(void)s;(void)p;sent_type=t;sent_length=n;}

static void own(atok_text *t,const UTFCHAR *data,size_t n){
    t->data=calloc(n+1,sizeof(UTFCHAR));assert(t->data);
    memcpy(t->data,data,n*sizeof(UTFCHAR));t->length=n;
}

int main(void)
{
    host_session s={0};
    s.id=7;
    atok_adapter *a=&s.ui;
    atok_adapter_init(a,NULL,&s);
    a->focused=1;
    own(&a->preedit,(const UTFCHAR[]){'c'},1);
    a->preedit_feedback=calloc(2,sizeof(uint32_t));
    a->preedit_feedback[0]=1;
    own(&a->electronic_names[0],(const UTFCHAR[]){'D'},1);
    own(&a->electronic_paths[0],(const UTFCHAR[]){'/','d'},2);
    own(&a->electronic_heading,(const UTFCHAR[]){'c'},1);
    own(&a->electronic_lookup_prefix,(const UTFCHAR[]){'c'},1);
    own(&a->electronic_body,(const UTFCHAR[]){'B'},1);
    a->electronic_count=1;a->electronic_selected=0;a->electronic_raw_enabled[0]=1;
    a->electronic_metadata_revision=5;a->electronic_body_revision=9;

    atok_adapter_key_transaction_begin(a);
    a->electronic_key_observed=7;
    /* Same KEY stream then appends an underlined 'x' before returning. */
    IMFeedback fb={.type=IM_DECORATION_FEEDBACK,.value=IMUnderline};
    IMFeedbackList fbl={1,&fb};
    UTFCHAR x[]={'x'};
    IMText ins={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=x,.feedback=&fbl};
    IMPreeditDrawCallbackStruct draw={.caret=2,.chg_first=1,.chg_length=0,.text=&ins};
    assert(atok_adapter_instruction(a,IMM_PREEDIT_DRAW,&draw)==1);
    atok_adapter_key_transaction_finish(a,1);
    assert(!atok_adapter_current_span_cache_fresh(a,0));
    assert(a->preedit.length==2&&a->preedit_feedback[0]==1&&a->preedit_feedback[1]==2);

    worker_dictionary_ops ops={0};
    ops.valid_text=valid_text;ops.text_equal=text_equal;ops.copy_text=copy_text;
    ops.read_title=read_title;ops.put_text=put_text;ops.send_message=send_message;
    sent_type=sent_length=0;
    int rc=worker_dictionary_current_span_cache_reply(&s,&ops);
    assert(rc==-2&&sent_type==0&&sent_length==0);

    free(a->electronic_names[0].data);a->electronic_names[0]=(atok_text){0};
    free(a->electronic_paths[0].data);a->electronic_paths[0]=(atok_text){0};
    free(a->electronic_heading.data);a->electronic_heading=(atok_text){0};
    free(a->electronic_lookup_prefix.data);a->electronic_lookup_prefix=(atok_text){0};
    free(a->electronic_body.data);a->electronic_body=(atok_text){0};
    a->electronic_count=0;a->electronic_selected=-1;
    atok_adapter_destroy(a);
    puts("PASS current-span stale KEY reply is rejected after preedit edit");
    return 0;
}
