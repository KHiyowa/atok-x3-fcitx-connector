/* Electronic-dictionary collection and reply construction.
 *
 * This unit owns provider identity, body/resource collection, markup resource
 * key extraction, saved provider ordering, candidate availability and the
 * explicit internal-link traversal. It performs no role/permission checks and
 * never decides whether a request is authorized: dispatch and the native
 * store capability gates stay in main.c. All LE side-effect suppression and
 * caller-owned state is reached through worker_dictionary_ops. */
#define _GNU_SOURCE
#include "worker_dictionary.h"

#include "../host/native_store.h"
#include "../ipc/wire.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AUDIO_MAX_BYTES (4u*1024u*1024u)
#define RAWDIC_BATCH_KEYS 8u
#define RAWDIC_MAX_BATCH_CALLS 64u
#define EDICT_PROFILE_SLOTS 30
#define DICTIONARY_IDENTITY_MAX 10

/* A COMMIT/FORWARD callback observed while a dictionary-only LE operation is
 * active is dropped and recorded here. Never relay it to the client. */
static int dictionary_query_in_progress;
static int dictionary_query_output_seen;

/* Stable public dictionary ids for explicit link traversal. A successful
 * Query19 records the initial metadata paths (including disabled slots) so a
 * later notification reorder cannot renumber the public electronic:N ids. The
 * candidate hash pins the snapshot to the page it was captured for. */
static atok_text dictionary_identity[HOST_SESSIONS][DICTIONARY_IDENTITY_MAX];
static uint64_t dictionary_identity_hash[HOST_SESSIONS];
static int dictionary_identity_count[HOST_SESSIONS];
/* Bit i is set only for ids actually exported by the last successful Query19
 * or resolved by a successful 109 hit. Disabled metadata paths are captured
 * for provider routing but are never clickable sources. */
static uint32_t dictionary_identity_published[HOST_SESSIONS];

static void dictionary_query_begin(void)
{
    dictionary_query_in_progress=1;
    dictionary_query_output_seen=0;
}

static void dictionary_query_end(void)
{
    dictionary_query_in_progress=0;
}

int worker_dictionary_query_active(void)
{
    return dictionary_query_in_progress;
}

int worker_dictionary_query_output_seen(void)
{
    return dictionary_query_output_seen;
}

void worker_dictionary_note_output(void)
{
    dictionary_query_output_seen=1;
}

int worker_dictionary_parse_electronic_id(const char *id, int *index)
{
    if(!id||strncmp(id,"electronic:",11)||id[11]<'0'||id[11]>'9'||id[12]) return 0;
    *index=id[11]-'0';
    return 1;
}

int worker_dictionary_identity_slot(const host_session *s)
{
    if(!s) return -1;
    for(int i=0;i<HOST_SESSIONS;i++) if(host_slot(i)==s) return i;
    return -1;
}

void worker_dictionary_identity_clear(int slot)
{
    if(slot<0||slot>=HOST_SESSIONS) return;
    for(int i=0;i<DICTIONARY_IDENTITY_MAX;i++) {
        free(dictionary_identity[slot][i].data);
        dictionary_identity[slot][i]=(atok_text){0};
    }
    dictionary_identity_count[slot]=0;
    dictionary_identity_hash[slot]=0;
    dictionary_identity_published[slot]=0;
}

/* A key/lookup invalidates the content authorization for the old candidate,
 * but the already-observed settings-slot ordering remains useful solely to
 * translate a captured private path into its public electronic:N identity.
 * Query19 repopulates publication bits before those IDs can authorize links. */
void worker_dictionary_identity_unpublish(int slot)
{
    if(slot<0||slot>=HOST_SESSIONS) return;
    dictionary_identity_hash[slot]=0;
    dictionary_identity_published[slot]=0;
}

static void dictionary_identity_capture(int slot,const atok_text *paths,int count,
                                        uint64_t hash,uint32_t published,
                                        const worker_dictionary_ops *ops)
{
    if(slot<0||slot>=HOST_SESSIONS) return;
    for(int i=0;i<DICTIONARY_IDENTITY_MAX;i++) {
        free(dictionary_identity[slot][i].data);
        dictionary_identity[slot][i]=(atok_text){0};
    }
    dictionary_identity_count[slot]=count<DICTIONARY_IDENTITY_MAX?count:DICTIONARY_IDENTITY_MAX;
    for(int i=0;i<dictionary_identity_count[slot];i++) {
        if(!paths[i].length||!ops->valid_text(&paths[i])) continue;
        dictionary_identity[slot][i].data=malloc(paths[i].length*sizeof(UTFCHAR));
        if(!dictionary_identity[slot][i].data) { worker_dictionary_identity_clear(slot); return; }
        memcpy(dictionary_identity[slot][i].data,paths[i].data,paths[i].length*sizeof(UTFCHAR));
        dictionary_identity[slot][i].length=paths[i].length;
    }
    dictionary_identity_hash[slot]=hash;
    dictionary_identity_published[slot]=published&((1u<<DICTIONARY_IDENTITY_MAX)-1u);
}

static uint32_t dictionary_identity_published_mask(int slot)
{
    return slot>=0&&slot<HOST_SESSIONS?dictionary_identity_published[slot]:0;
}

static const atok_text *dictionary_identity_path(int slot,int index)
{
    if(slot<0||slot>=HOST_SESSIONS||index<0||index>=dictionary_identity_count[slot]) return NULL;
    return dictionary_identity[slot][index].length?&dictionary_identity[slot][index]:NULL;
}

int worker_dictionary_identity_index(int slot,const atok_text *path)
{
    if(slot<0||slot>=HOST_SESSIONS) return -1;
    for(int i=0;i<dictionary_identity_count[slot];i++)
        if(dictionary_identity[slot][i].length&&path&&
           dictionary_identity[slot][i].length==path->length&&
           (!path->length||(dictionary_identity[slot][i].data&&path->data&&
            !memcmp(dictionary_identity[slot][i].data,path->data,
                    path->length*sizeof(UTFCHAR))))) return i;
    return -1;
}

static uint32_t dictionary_sequence(const worker_dictionary_ops *ops)
{
    uint32_t id=ops->request_id();
    return id?id:1;
}

static void dictionary_diag_error(const worker_dictionary_ops *ops,
                                  const atok_adapter *a,const char *stage,
                                  uint32_t emitted)
{
    if(!ops->diag_enabled()) return;
    /* Categorical failure metadata only: no name, path, body or title text. */
    fprintf(stderr,"dictionary query result=error stage=%s meta=%u body=%u selected=%d count=%d emitted=%u\n",
            stage,a->electronic_metadata_revision,a->electronic_body_revision,
            a->electronic_selected,a->electronic_count,emitted);
}

static void dictionary_diag_ok(const worker_dictionary_ops *ops,int count,uint32_t emitted)
{
    if(!ops->diag_enabled()) return;
    fprintf(stderr,"dictionary query result=ok count=%d emitted=%u\n",count,emitted);
}

/* Discover only the dictionary resource identifiers actually referenced by
 * the copied body. No URL, filename, or arbitrary numeric text is treated as
 * a resource key. */
static int resource_add(rawdic_key *keys,size_t *count,uint32_t type,uint32_t key)
{
    for(size_t i=0;i<*count;i++) if(keys[i].type==type&&keys[i].key==key)return 0;
    if(*count>=(AUX_WIRE_MAX_VALUES-5u)/2u)return -1;
    keys[*count]=(rawdic_key){type,key};++*count;return 0;
}

static int hex_digit(uint16_t c)
{
    if(c>='0'&&c<='9') return c-'0';
    if(c>='a'&&c<='f') return c-'a'+10;
    if(c>='A'&&c<='F') return c-'A'+10;
    return -1;
}

static uint16_t ascii_fold(uint16_t c)
{
    return c>='A'&&c<='Z'?(uint16_t)(c+('a'-'A')):c;
}

static int markup_space(uint16_t c)
{
    return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\f';
}

static int name_char(uint16_t c)
{
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||
           (c>='0'&&c<='9')||c=='_'||c=='-'||c==':';
}

static int word_equal(const atok_text *body,size_t start,size_t length,const char *word)
{
    if(strlen(word)!=length)return 0;
    for(size_t i=0;i<length;i++)if(ascii_fold(body->data[start+i])!=ascii_fold((uint8_t)word[i]))return 0;
    return 1;
}

static size_t markup_tag_end(const atok_text *body,size_t start)
{
    uint16_t quote=0;
    for(size_t i=start;i<body->length;i++) {
        uint16_t c=body->data[i];
        if(quote){if(c==quote)quote=0;continue;}
        if(c=='\''||c=='\"'){quote=c;continue;}
        if(c=='>')return i;
    }
    return body->length;
}

static void parse_resource_attributes(const atok_text *body,size_t pos,size_t end,
                                      int image,uint32_t *found,size_t *found_count)
{
    static const char *const attrs[]={"source","vsource","xsource1","xsource2","xvsource1","xvsource2"};
    while(pos<end) {
        while(pos<end&&markup_space(body->data[pos]))++pos;
        if(pos>=end||body->data[pos]=='/')break;
        if(!name_char(body->data[pos])){++pos;continue;}
        size_t name_start=pos;
        while(pos<end&&name_char(body->data[pos]))++pos;
        size_t name_length=pos-name_start;int ref=-1;
        if(image) {
            for(size_t a=0;a<sizeof(attrs)/sizeof(attrs[0]);a++)
                if(word_equal(body,name_start,name_length,attrs[a])){ref=(int)a;break;}
        } else if(word_equal(body,name_start,name_length,"source"))ref=0;
        while(pos<end&&markup_space(body->data[pos]))++pos;
        if(pos>=end||body->data[pos]!='=')continue;
        ++pos;while(pos<end&&markup_space(body->data[pos]))++pos;
        if(pos>=end)break;
        uint16_t quote=0;
        if(body->data[pos]=='\''||body->data[pos]=='\"')quote=body->data[pos++];
        size_t value_start=pos,value_end=pos;
        if(quote){while(pos<end&&body->data[pos]!=quote)++pos;value_end=pos;if(pos<end)++pos;else ref=-1;}
        else {
            while(pos<end&&!markup_space(body->data[pos])&&body->data[pos]!='/')++pos;
            value_end=pos;
            if(pos<end&&body->data[pos]=='/'){
                size_t tail=pos+1;while(tail<end&&markup_space(body->data[tail]))++tail;
                if(tail!=end)ref=-1;
            }
        }
        if(ref<0||value_start==value_end)continue;
        int negative=0;size_t digits_start=value_start;
        if(value_start<value_end&&body->data[value_start]=='-'){negative=1;++digits_start;}
        uint64_t value=0;int valid=digits_start<value_end;
        for(size_t i=digits_start;i<value_end&&valid;i++){
            uint16_t c=body->data[i];if(c<'0'||c>'9'){valid=0;break;}
            unsigned digit=(unsigned)(c-'0');
            uint64_t limit=negative?UINT64_C(2147483648):UINT32_MAX;
            if(value>(limit-digit)/10u){valid=0;break;}
            value=value*10+digit;
        }
        if(valid&&*found_count<6) {
            if(negative)value=(uint32_t)(-(int64_t)value);
            found[(*found_count)++]=(uint32_t)value;
        }
    }
}

static int collect_resource_keys_split(const atok_text *body,rawdic_key *keys,size_t *count,
                                       rawdic_key *sound_keys,size_t *sound_count)
{
    *count=0;*sound_count=0;if(resource_add(keys,count,4,0)<0)return -1;
    if(!body||!body->data)return body&&body->length?-1:0;
    if(body->length>32768)return -1;
    uint32_t *td_styles=calloc(body->length+1,sizeof(*td_styles));
    if(!td_styles)return -1;
    size_t td_depth=0;
    uint32_t ext_style=0;
    for(size_t i=0;i<body->length;i++){
        if(body->data[i]!='<')continue;
        if(i+3<body->length&&body->data[i+1]=='!'&&body->data[i+2]=='-'&&body->data[i+3]=='-'){
            size_t q=i+4;while(q+2<body->length&&!(body->data[q]=='-'&&body->data[q+1]=='-'&&body->data[q+2]=='>'))++q;
            if(q+2<body->length)i=q+2;else break;
            continue;
        }
        size_t name_start=i+1;int closing=0;
        if(name_start<body->length&&body->data[name_start]=='/'){closing=1;++name_start;}
        if(name_start>=body->length||body->data[name_start]=='!'||body->data[name_start]=='?')continue;
        size_t p=name_start;while(p<body->length&&name_char(body->data[p]))++p;
        if(p==name_start)continue;
        size_t name_length=p-name_start,end=markup_tag_end(body,p);
        if(end==body->length)break;
        int ext_tag=name_length==5&&ascii_fold(body->data[name_start])=='e'&&
            ascii_fold(body->data[name_start+1])=='x'&&ascii_fold(body->data[name_start+2])=='t'&&
            hex_digit(body->data[name_start+3])>=0&&hex_digit(body->data[name_start+4])>=0;
        if(closing) {
            if(word_equal(body,name_start,name_length,"TD")) {
                ext_style=td_depth?td_styles[--td_depth]:0;
            } else if(ext_tag||word_equal(body,name_start,name_length,"CONTENTS"))ext_style=0;
            i=end;continue;
        }
        if(word_equal(body,name_start,name_length,"TD")) {
            if(td_depth>=body->length){free(td_styles);return -1;}
            td_styles[td_depth++]=ext_style;ext_style=0;i=end;continue;
        }
        int image=word_equal(body,name_start,name_length,"IMG");
        if(ext_tag){
            int h=hex_digit(body->data[name_start+3]),l=hex_digit(body->data[name_start+4]);
            uint32_t id=(uint32_t)(h*16+l);
            if(resource_add(keys,count,1,id)<0){free(td_styles);return -1;}
            ext_style|=id;
            if(ext_style&&resource_add(keys,count,1,ext_style)<0){free(td_styles);return -1;}
        } else if(name_length==2&&ascii_fold(body->data[name_start])=='i'&&
                  body->data[name_start+1]>='1'&&body->data[name_start+1]<='3'){
            if(resource_add(keys,count,2,(uint32_t)(body->data[name_start+1]-'0'))<0){free(td_styles);return -1;}
        }
        int sound=word_equal(body,name_start,name_length,"SOUND");
        if(image||sound){
            uint32_t ids[6];size_t id_count=0;
            parse_resource_attributes(body,p,end,image,ids,&id_count);
            for(size_t r=0;r<id_count;r++)
                if(resource_add(sound?sound_keys:keys,sound?sound_count:count,3,ids[r])<0){free(td_styles);return -1;}
        }
        i=end;
    }
    free(td_styles);
    return 0;
}

/* Keep the parser utility's historical combined-key behavior for its unit
 * fixtures; production collection requests SOUND keys through the dedicated
 * channel so they cannot inherit image decode/budget policy. */
int worker_dictionary_collect_resource_keys(const atok_text *body,rawdic_key *keys,size_t *count)
{
    rawdic_key sound_keys[(AUX_WIRE_MAX_VALUES-5u)/2u];size_t sound_count=0;
    if(collect_resource_keys_split(body,keys,count,sound_keys,&sound_count)<0)return -1;
    for(size_t i=0;i<sound_count;i++)if(resource_add(keys,count,sound_keys[i].type,sound_keys[i].key)<0)return -1;
    return 0;
}

/* A raw reply is borrowed until host_aux_get_done. Decode and copy it entirely
 * inside one readonly/output-suppressed scope, then hand only owned data back. */
static int fetch_raw_resource_batch(const worker_dictionary_ops *ops,uint32_t sid,
                                    const atok_text *path,const rawdic_key *keys,
                                    size_t count,atok_adapter *adapter,
                                    uint64_t state_before,size_t max_bytes,
                                    rawdic_result *decoded)
{
    if(!path||!path->data||!path->length||path->length>INT_MAX||
       path->length>SIZE_MAX/sizeof(UTFCHAR)||!keys||!count||
       count>RAWDIC_BATCH_KEYS||count>(AUX_WIRE_MAX_VALUES-5u)/2u||
       count>(INT_MAX-5)/2)return -1;
    memset(decoded,0,sizeof(*decoded));
    int *ints=calloc(5+2*count,sizeof(*ints));if(!ints)return -1;
    ints[0]=(int)(5+2*count);ints[1]=1;ints[2]=(int)0x8c200011u;
    ints[3]=(int)dictionary_sequence(ops);ints[4]=(int)count;
    for(size_t i=0;i<count;i++){
        ints[5+2*i]=(int)keys[i].type;ints[6+2*i]=(int)keys[i].key;
    }
    UTFCHAR *path_copy=malloc(path->length*sizeof(*path_copy));
    if(!path_copy){free(ints);return -1;}
    memcpy(path_copy,path->data,path->length*sizeof(*path_copy));
    IMText native_path={.encoding=UTF16_CODESET,.char_length=(int)path->length};
    native_path.text.utf_chars=path_copy;
    IMAuxDrawCallbackStruct *reply=NULL;
    int result=-1,scope=0,called=0;
    if(ops->detail_state_hash(adapter)!=state_before||host_readonly_begin(0x8c200011u)<0)goto done;
    scope=1;called=1;
    dictionary_query_begin();
    if(host_aux_get(sid,1,(int)(5+2*count),ints,1,&native_path,&reply)<0||!reply||
       reply->aux_index!=1||!reply->aux_name||strcmp(reply->aux_name,"jp.co.justsystem.atokx3.BasicAux")||
       !reply->integer_values||reply->count_integer_values<5||reply->count_string_values<0||
       reply->count_string_values>(int)AUX_WIRE_MAX_VALUES||
       (size_t)reply->count_integer_values>5+4*count||!reply->string_values)goto done;
    if(worker_dictionary_query_output_seen()||ops->detail_state_hash(adapter)!=state_before)goto done;
    size_t ni=(size_t)reply->count_integer_values,ns=(size_t)reply->count_string_values;
    aux_value *values=calloc(ns?ns:1,sizeof(*values));if(!values)goto done;
    for(size_t i=0;i<ns;i++){
        IMText *t=&reply->string_values[i];
        if(t->encoding!=UTF16_CODESET||
           (t->char_length&&!t->text.utf_chars)){free(values);goto done;}
        values[i].length=(uint32_t)t->char_length;
        values[i].units=(uint16_t *)t->text.utf_chars;
    }
    int dr=ops->decode_rawdic((const uint32_t *)reply->integer_values,ni,values,ns,
        (const uint16_t *)path_copy,path->length,keys,count,max_bytes,decoded);
    free(values);
    if(dr==RAWDIC_LIMIT)result=1;
    else if(dr==0)result=0;
done:
    /* Cleanup itself is part of the transaction: it may emit output or mutate
     * adapter state, so never leave suppression or readonly scope early. */
    if(called)host_aux_get_done(sid);
    if(scope&&host_readonly_end()<0)result=-1;
    if(worker_dictionary_query_output_seen()||ops->detail_state_hash(adapter)!=state_before)result=-1;
    dictionary_query_end();
    if(result<0)rawdic_result_free(decoded);
    free(path_copy);free(ints);return result;
}

static int append_decoded_resource_items(const worker_dictionary_ops *ops,
                                         const rawdic_result *decoded,
                                         unsigned char *payload,size_t *length,
                                         size_t *budget,uint32_t *resource_count)
{
    for(size_t i=0;i<decoded->count;i++){
        const rawdic_item *it=&decoded->items[i];
        if(it->text_length>SIZE_MAX/sizeof(uint16_t))return -1;
        size_t consumed=it->text_length*sizeof(uint16_t);
        if(it->data_length>SIZE_MAX-consumed)return -1;
        consumed+=it->data_length;
        if(consumed>*budget){
            if(ops->diag_enabled())fprintf(stderr,"dictionary resources result=omitted reason=aggregate-budget\n");
            continue;
        }
        if(it->data_length>SIZE_MAX-20||
           it->text_length>(SIZE_MAX-20-it->data_length)/2)return -1;
        size_t needed=20+2*it->text_length+it->data_length;
        if(*length>WIRE_MAX-16||needed>WIRE_MAX-16-*length||
           it->data_length>UINT32_MAX||*resource_count==UINT32_MAX)return -1;
        size_t pos=*length;
        wire_put(payload+pos,it->key.type);pos+=4;
        wire_put(payload+pos,it->key.key);pos+=4;
        wire_put(payload+pos,it->format);pos+=4;
        pos+=ops->put_text(payload+pos,(UTFCHAR *)it->text,it->text_length);
        wire_put(payload+pos,(uint32_t)it->data_length);pos+=4;
        if(it->data_length)memcpy(payload+pos,it->data,it->data_length);
        pos+=it->data_length;*length=pos;*budget-=consumed;++*resource_count;
    }
    return 0;
}

/* Return 1 when the query-wide bounded-call budget is exhausted, 0 on success,
 * and -1 for malformed data or any side effect. Limit hits narrow the requested
 * key set at the same decode cap; a single over-cap key is omitted. */
static int append_raw_resource_range(const worker_dictionary_ops *ops,uint32_t sid,
                                     const atok_text *path,const rawdic_key *keys,
                                     size_t count,unsigned char *payload,size_t *length,
                                     size_t *budget,atok_adapter *adapter,
                                     uint64_t state_before,size_t *batch_calls,
                                     uint32_t *resource_count)
{
    if(*batch_calls>=RAWDIC_MAX_BATCH_CALLS)return 1;
    ++*batch_calls;
    rawdic_result decoded={0};
    int fetched=fetch_raw_resource_batch(ops,sid,path,keys,count,adapter,state_before,
                                         128u*1024u,&decoded);
    if(fetched<0)return -1;
    if(fetched==1){
        rawdic_result_free(&decoded);
        if(count==1){
            if(ops->diag_enabled())fprintf(stderr,"dictionary resources result=omitted reason=decoded-resource-cap\n");
            return 0;
        }
        size_t left=count/2;
        int rc=append_raw_resource_range(ops,sid,path,keys,left,payload,length,budget,
                                         adapter,state_before,batch_calls,resource_count);
        if(rc!=0)return rc;
        return append_raw_resource_range(ops,sid,path,keys+left,count-left,payload,length,
                                         budget,adapter,state_before,batch_calls,resource_count);
    }
    int rc=append_decoded_resource_items(ops,&decoded,payload,length,budget,resource_count);
    rawdic_result_free(&decoded);return rc;
}

static int append_raw_resources(const worker_dictionary_ops *ops,uint32_t sid,
                                const atok_text *path,const atok_text *body,
                                unsigned char *payload,size_t *length,size_t *budget,
                                atok_adapter *adapter,uint64_t state_before,
                                size_t *batch_calls,const char *dictionary_id,
                                size_t *audio_total)
{
    rawdic_key keys[(AUX_WIRE_MAX_VALUES-5u)/2u],sound_keys[(AUX_WIRE_MAX_VALUES-5u)/2u];
    size_t count=0,sound_count=0;
    if(collect_resource_keys_split(body,keys,&count,sound_keys,&sound_count)<0||!count||count>(AUX_WIRE_MAX_VALUES-5)/2)return -1;
    if(*length>WIRE_MAX-16||WIRE_MAX-16-*length<4)return -1;
    size_t count_offset=*length;wire_put(payload+*length,0);*length+=4;
    uint32_t resource_count=0;
    for(size_t start=0;start<count;start+=RAWDIC_BATCH_KEYS){
        size_t batch=count-start;
        if(batch>RAWDIC_BATCH_KEYS)batch=RAWDIC_BATCH_KEYS;
        int rc=append_raw_resource_range(ops,sid,path,keys+start,batch,payload,length,budget,
                                         adapter,state_before,batch_calls,&resource_count);
        if(rc<0)return -1;
        if(rc>0){
            if(ops->diag_enabled())fprintf(stderr,"dictionary resources result=omitted reason=batch-call-cap\n");
            break;
        }
    }
    for(size_t i=0;i<sound_count;i++){
        int duplicated=0;
        for(size_t j=0;j<count;j++)if(keys[j].type==sound_keys[i].type&&keys[j].key==sound_keys[i].key){duplicated=1;break;}
        if(duplicated||*audio_total>AUDIO_MAX_BYTES*2u-1u)continue;
        rawdic_result audio={0};
        int fetched=fetch_raw_resource_batch(ops,sid,path,&sound_keys[i],1,adapter,state_before,
                                             AUDIO_MAX_BYTES,&audio);
        if(fetched<0){rawdic_result_free(&audio);return -1;}
        if(fetched==0&&audio.count==1){
            rawdic_item *item=&audio.items[0];
            if((item->format==16||item->format==17)&&item->data_length&&
               item->data_length<=AUDIO_MAX_BYTES&&item->data_length<=AUDIO_MAX_BYTES*2u-*audio_total&&
               ops->send_audio_chunks(sid,dictionary_id,sound_keys[i].key,item->format,
                                      item->data,item->data_length)==0){
                if(*length>WIRE_MAX-16-20){rawdic_result_free(&audio);return -1;}
                size_t pos=*length;
                wire_put(payload+pos,3);pos+=4;wire_put(payload+pos,sound_keys[i].key);pos+=4;
                wire_put(payload+pos,item->format);pos+=4;wire_put(payload+pos,0);pos+=4;
                wire_put(payload+pos,0);pos+=4;*length=pos;++resource_count;*audio_total+=item->data_length;
            }
        }
        rawdic_result_free(&audio);
    }
    wire_put(payload+count_offset,resource_count);
    return 0;
}

/* The saved [辞書引き] numeric slot order is configuration metadata only. It
 * orders the providers the LE actually reports; it never enables or authorizes
 * one. The profile is read through the same private ownership/mode/race-checked
 * reader as the settings readback, from the pinned native store in native mode.
 * A basename that matches more than one LE path is ambiguous and is left in LE
 * order rather than assigned to the wrong provider. */
static int edict_slot_key(char *out,size_t cap,const char *prefix,int slot)
{
    size_t n=strlen(prefix);
    if(slot<1||slot>EDICT_PROFILE_SLOTS||n+7>cap)return -1;
    memcpy(out,prefix,n);
    size_t k=n;
    if(slot>=10){out[k++]=(char)0xef;out[k++]=(char)0xbc;out[k++]=(char)(0x90+slot/10);}
    out[k++]=(char)0xef;out[k++]=(char)0xbc;out[k++]=(char)(0x90+slot%10);
    out[k]=0;return 0;
}

static int edict_path_basename(const worker_dictionary_ops *ops,const atok_text *path,char **out)
{
    *out=NULL;
    if(!path||!path->length||!path->data)return 0;
    size_t start=0;
    for(size_t i=0;i<path->length;i++)if(path->data[i]=='/')start=i+1;
    if(start>=path->length)return 0;
    char *name=ops->utf8_from_units(path->data+start,path->length-start);
    if(!name)return -1;
    *out=name;return 0;
}

static void edict_identity_order(int *order,int count)
{
    for(int i=0;i<count;i++)order[i]=i;
}

static void build_edict_order_internal(const worker_dictionary_ops *ops,
                                       const atok_text *paths,int count,int order[10])
{
    edict_identity_order(order,count);
    if(count<=1)return;
    dicset_profile *profile=NULL;
    if(ops->read_profile(&profile,host_native_mode())<0){dicset_profile_free(profile);return;}
    char *base[10]={0};
    for(int i=0;i<count;i++){
        if(edict_path_basename(ops,&paths[i],&base[i])<0){
            for(int j=0;j<count;j++)free(base[j]);
            dicset_profile_free(profile);return;
        }
    }
    const char *slots[EDICT_PROFILE_SLOTS*2];int slot_count=0;
    static const char *prefixes[2]={"日本語辞書","英語辞書"};
    for(int lang=0;lang<2;lang++)for(int slot=1;slot<=EDICT_PROFILE_SLOTS;slot++){
        char key[64];
        if(edict_slot_key(key,sizeof key,prefixes[lang],slot)<0)continue;
        const char *flag=NULL,*name=NULL;
        int found=dicset_profile_edict_value(profile,key,&flag,&name);
        if(found<0){
            for(int i=0;i<count;i++)free(base[i]);
            dicset_profile_free(profile);return;
        }
        if(found>0||!name||!*name)continue;
        int duplicate=0;
        for(int i=0;i<slot_count;i++)if(!strcmp(slots[i],name)){duplicate=1;break;}
        if(!duplicate)slots[slot_count++]=name;
    }
    int used[10]={0},next=0;
    for(int s=0;s<slot_count;s++){
        int match=-1,matches=0;
        for(int i=0;i<count;i++)if(base[i]&&!strcmp(base[i],slots[s])){match=i;matches++;}
        if(matches!=1||used[match])continue;
        order[next++]=match;used[match]=1;
    }
    for(int i=0;i<count;i++)if(!used[i])order[next++]=i;
    if(next!=count)edict_identity_order(order,count);
    for(int i=0;i<count;i++)free(base[i]);
    dicset_profile_free(profile);
}

void worker_dictionary_build_edict_order(const atok_text *paths,int count,int order[10],
                                         const worker_dictionary_ops *ops)
{
    build_edict_order_internal(ops,paths,count,order);
}

static uint64_t page_signature(const atok_adapter *a)
{
    uint64_t h=1469598103934665603ull;
    h=(h^(uint32_t)a->page_start)*1099511628211ull;
    h=(h^(uint32_t)a->page_count)*1099511628211ull;
    for(int i=0;i<a->page_count&&i<9;i++) {
        h=(h^(uint32_t)a->candidates[i].length)*1099511628211ull;
        for(size_t j=0;j<a->candidates[i].length;j++) h=(h^a->candidates[i].data[j])*1099511628211ull;
    }
    return h;
}

int worker_dictionary_query_availability(host_session *s,uint32_t ordinal,
                                         const worker_dictionary_ops *ops)
{
    atok_adapter *a=&s->ui;
    if(!ops->ordinary_session(s->id)||!a->focused||!a->visible||a->page_count<1||a->page_count>9||
       a->ordinal!=(int)ordinal||a->page_ordinal<1||a->page_ordinal>a->page_count||
       a->page_start+a->page_ordinal!=(int)ordinal) return -2;
    uint64_t sig=page_signature(a);
    if(sig!=s->availability_signature || a->page_revision!=s->availability_page_revision) {
        memset(s->availability_valid,0,sizeof(s->availability_valid));
        s->availability_signature=sig;
        s->availability_page_revision=a->page_revision;
    }
    int slot=a->page_ordinal-1;
    if(!s->availability_valid[slot]) {
        uint64_t before=ops->detail_state_hash(a); uint32_t seq=dictionary_sequence(ops);
        IMAuxDrawCallbackStruct *r=NULL;
        dictionary_query_begin();
        int rc=host_basic_dictionary_availability(s->id,ordinal,seq,&r);
        dictionary_query_end();
        int ok=rc==0&&!worker_dictionary_query_output_seen()&&ops->detail_state_hash(a)==before&&
            a->focused&&a->visible&&a->ordinal==(int)ordinal;
        if(!ok||!r||r->count_integer_values<6||!r->integer_values) { memset(s->availability_valid,0,sizeof(s->availability_valid)); if(rc==0)host_aux_get_done(s->id); return -1; }
        const int *v=r->integer_values; int count=v[4];
        if(v[0]!=6+count||v[1]!=0||v[2]!=(int)0x81301006u||v[3]!=(int)seq||count!=a->page_count||count<1||count>9||r->count_integer_values!=6+count||r->count_string_values!=0) {memset(s->availability_valid,0,sizeof(s->availability_valid));host_aux_get_done(s->id);return -1;}
        for(int i=0;i<count;i++) if(v[6+i]!=0&&v[6+i]!=1){memset(s->availability_valid,0,sizeof(s->availability_valid));host_aux_get_done(s->id);return -1;}
        for(int i=0;i<count;i++){s->availability_value[i]=v[6+i];s->availability_valid[i]=1;}
        host_aux_get_done(s->id);
    }
    return s->availability_value[slot];
}

int worker_dictionary_reply_version(host_session *s,uint32_t ordinal,uint32_t schema,
                                    const worker_dictionary_ops *ops)
{
    if(schema!=1&&schema!=2)return -2;
    atok_adapter *a=&s->ui;
    const int was_visible=a->visible;
    const int hidden_current=!was_visible && ops->hidden_detail_current(s,ordinal);
    if(!ops->ordinary_session(s->id)||!a->focused||(!was_visible&&!hidden_current)||a->total<=0||
       a->ordinal!=(int)ordinal||a->page_count<=0||a->page_count>9||
       a->page_start<0||a->page_start>a->total||a->page_count>a->total-a->page_start||
       a->page_ordinal<=0||a->page_ordinal>a->page_count||
       a->ordinal!=a->page_start+a->page_ordinal) {
        dictionary_diag_error(ops,a,"guard",0);
        return -2;
    }
    const uint64_t before=ops->detail_state_hash(a);
    const atok_text *chosen_title=&a->candidates[a->page_ordinal-1];
    const char *stage="title";
    if(!ops->valid_text(chosen_title)||!chosen_title->length) {
        dictionary_diag_error(ops,a,stage,0);
        return -1;
    }
    atok_text names[10]={{0}},paths[10]={{0}},original_path={0};
    unsigned char *payload=NULL;
    int failure=-1;
    int detail_restore_needed=0;
    uint32_t emitted=0,emitted_mask=0;
    size_t resource_budget=96u*1024u,raw_batch_calls=0,audio_total=0;
    int count=atok_adapter_electronic_count(a);
    if(count<0||count>10) {
        dictionary_diag_error(ops,a,"count",0);
        return -1;
    }
    /* Initial zero metadata is not a valid no-hit: ask the LE to prepare its
       electronic dictionary view using the fixed public BasicAux operation. */
    {
        uint32_t seq=dictionary_sequence(ops);
        unsigned mr=a->electronic_metadata_revision, br=a->electronic_body_revision;
        detail_restore_needed=1;
        stage="prepare";
        dictionary_query_begin();
        int rc=host_basic_dictionary_prepare(s->id,ordinal,seq);
        dictionary_query_end();
        if(worker_dictionary_query_output_seen()){failure=-2;goto bad;}
        if(rc<0||ops->detail_state_hash(a)!=before||a->focused!=1||a->visible!=was_visible||
           a->ordinal!=(int)ordinal||a->electronic_metadata_revision==mr||
           a->electronic_body_revision==br) goto bad;
        count=atok_adapter_electronic_count(a);
        if(count<0||count>10)goto bad;
    }
    stage="collect";
    int raw_enabled[10]={0};
    for(int i=0;i<count;i++) {
        const atok_text *name=atok_adapter_electronic_name(a,i),*path=atok_adapter_electronic_path(a,i);
        if(!name||!path||!ops->valid_text(name)||!ops->valid_text(path)) goto bad;
        if(ops->copy_text(name,&names[i])<0||ops->copy_text(path,&paths[i])<0) goto bad;
        raw_enabled[i]=atok_adapter_electronic_raw_enabled(a,i);
    }
    /* The LE may replace the notification name with an empty string on every
       metadata callback, including the prepare/select callbacks below. Recover
       a missing name from the formal read-only header using the copied path,
       and retain it locally for the whole selection/restoration sequence. A
       failed recovery simply omits that slot; it never manufactures a label. */
    for(int i=0;i<count;i++)
        if(raw_enabled[i]&&!names[i].length&&paths[i].length)
            (void)ops->read_title(&names[i],&paths[i]);
    /* Restore only a known, non-empty path. An empty placeholder is not a
       selectable identity and must never be sent back to the LE. */
    int prepared_selected=a->electronic_selected;
    if(prepared_selected>=0&&prepared_selected<count&&raw_enabled[prepared_selected]&&
       paths[prepared_selected].length&&ops->valid_text(&paths[prepared_selected])) {
        if(ops->copy_text(&paths[prepared_selected],&original_path)<0)goto bad;
    }
    /* original_path above must come from the LE metadata order. Only after it is
       captured do we may permute the copied provider arrays into the saved
       [辞書引き] slot order. IDs, emitted_mask and dictionary_identity_capture
       all use that permuted order; LE selection still resolves each path in the
       adapter's current metadata order. */
    {
        int order[10];
        build_edict_order_internal(ops,paths,count,order);
        atok_text name_order[10],path_order[10];int enabled_order[10];
        for(int pos=0;pos<count;pos++){
            int src=order[pos];
            name_order[pos]=names[src];path_order[pos]=paths[src];enabled_order[pos]=raw_enabled[src];
        }
        for(int pos=0;pos<count;pos++){
            names[pos]=name_order[pos];paths[pos]=path_order[pos];raw_enabled[pos]=enabled_order[pos];
        }
    }
    stage="payload";
    payload=malloc(WIRE_MAX-16); if(!payload)goto bad;
    size_t n=0; wire_put(payload+n,schema); n+=4; wire_put(payload+n,ordinal); n+=4;
    const atok_text *title=chosen_title;
    if(!ops->valid_text(title)||n+4+2*title->length+4>WIRE_MAX-16)goto bad;
    n+=ops->put_text(payload+n,title->data,title->length);
    size_t count_offset=n; wire_put(payload+n,0); n+=4;
    for(int i=0;i<count;i++) {
        const atok_text *name=&names[i],*path=&paths[i];
        /* Missing either field means the slot is not displayable. Skip it
           before any selection so an incomplete selected slot cannot supply
           its cached body to another path. The raw LE flag is used here only
           together with a non-empty name and path; recovery never promotes a
           slot the LE marked disabled. */
        if(!name->length||!path->length||!raw_enabled[i]) continue;
        stage="identity";
        int target_index=-1;
        for(int j=0;j<a->electronic_count;j++) if(ops->text_equal(path,&a->electronic_paths[j])) { target_index=j; break; }
        if(target_index<0) goto bad;
        if(a->electronic_selected!=target_index) {
            stage="select";
            uint32_t seq=dictionary_sequence(ops);
            IMText text={.encoding=UTF16_CODESET,.char_length=path->length};
            text.text.utf_chars=path->data;
            unsigned mr=a->electronic_metadata_revision, br=a->electronic_body_revision;
            dictionary_query_begin();
            int rc=host_basic_dictionary_select(s->id,ordinal,seq,target_index,&text);
            dictionary_query_end();
            if(worker_dictionary_query_output_seen()){failure=-2;goto bad;}
            if(ops->detail_state_hash(a)!=before||a->focused!=1||a->visible!=was_visible||a->ordinal!=(int)ordinal) {failure=-2;goto bad;}
            if(rc<0||a->electronic_metadata_revision==mr||
               a->electronic_body_revision==br||a->electronic_selected<0||a->electronic_selected>=a->electronic_count||
               !ops->text_equal(path,&a->electronic_paths[a->electronic_selected])) goto bad;
        } else if(a->electronic_metadata_revision==0||a->electronic_body_revision==0||
                  a->electronic_selected<0||a->electronic_selected>=a->electronic_count||
                  !ops->text_equal(path,&a->electronic_paths[a->electronic_selected])) goto bad;
        stage="body";
        const atok_text *body=atok_adapter_electronic_body(a);
        if(!ops->valid_text(body)||!body->length) goto bad;
        size_t need=12+2*(3+name->length+body->length);
        if(need>WIRE_MAX-16-n) goto bad;
        char id[32]; int idn=snprintf(id,sizeof(id),"electronic:%d",i);
        uint16_t idunits[32]; for(int j=0;j<idn;j++) idunits[j]=(uint8_t)id[j];
        atok_text ident={idunits,(size_t)idn};
        n+=ops->put_text(payload+n,ident.data,ident.length);
        n+=ops->put_text(payload+n,name->data,name->length);
        n+=ops->put_text(payload+n,body->data,body->length);
        if(schema==2) {
            atok_text body_copy={0};
            if(ops->copy_text(body,&body_copy)<0)goto bad;
            size_t raw_start=n;
            char audio_id[32];int audio_idn=snprintf(audio_id,sizeof(audio_id),"electronic:%d",i);
            if(audio_idn<=0||(size_t)audio_idn>=sizeof(audio_id)||
               append_raw_resources(ops,s->id,path,&body_copy,payload,&n,&resource_budget,a,before,&raw_batch_calls,audio_id,&audio_total)<0) {
                free(body_copy.data);n=raw_start;goto bad;
            }
            free(body_copy.data);
        }
        emitted_mask|=1u<<i;
        ++emitted;
    }
    if(original_path.length) {
        stage="restore";
        int restore=-1;
        for(int j=0;j<a->electronic_count;j++)
            if(a->electronic_paths[j].length&&ops->text_equal(&original_path,&a->electronic_paths[j])){restore=j;break;}
        /* A formerly known non-empty identity must remain addressable. If it
           disappears after switching, treat the state as stale and fail this
           query rather than silently accepting another slot. */
        if(restore<0)goto bad;
        if(a->electronic_selected!=restore) {
            uint32_t seq=dictionary_sequence(ops);
            IMText text={.encoding=UTF16_CODESET,.char_length=original_path.length};
            text.text.utf_chars=original_path.data;
            unsigned mr=a->electronic_metadata_revision,br=a->electronic_body_revision;
            dictionary_query_begin();
            int rc=host_basic_dictionary_select(s->id,ordinal,seq,restore,&text);
            dictionary_query_end();
            if(worker_dictionary_query_output_seen()){failure=-2;goto bad;}
            if(ops->detail_state_hash(a)!=before||a->focused!=1||a->visible!=was_visible||a->ordinal!=(int)ordinal) {failure=-2;goto bad;}
            if(rc<0||a->electronic_metadata_revision==mr||
               a->electronic_body_revision==br||a->electronic_selected<0||
               a->electronic_selected>=a->electronic_count||
               !ops->text_equal(&original_path,&a->electronic_paths[a->electronic_selected]))goto bad;
        }
    }
    stage="state";
    if(ops->detail_state_hash(a)!=before||a->focused!=1||a->visible!=was_visible) {failure=-2;goto bad;}
    /* Preparing the electronic dictionary switches the LE out of homonym
       mode. Re-arm the selected candidate's homonyms after copying/restoring
       all dictionary data, so the next selection can refresh its details. */
    stage="ensure";
    if(detail_restore_needed && ops->ensure_detail(s,ordinal)<0) {failure=-2;goto bad;}
    /* The engine interaction is intentionally ephemeral; the IPC exposes only
       copied title/name/body text and never the raw product path. */
    wire_put(payload+count_offset,emitted);
    /* Pin public ids to the initial metadata paths, not the post-restore
       ordering. A later candidate change invalidates them through the hash. */
    dictionary_identity_capture(worker_dictionary_identity_slot(s),paths,count,before,emitted_mask,ops);
    ops->send_message(W_DICTIONARIES_REPLY,s->id,payload,(uint32_t)n);
    dictionary_diag_ok(ops,a->electronic_count,emitted);
    free(payload);
    free(original_path.data);
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);} return 0;
bad:
    if(detail_restore_needed && a->focused && a->visible==was_visible && a->ordinal==(int)ordinal)
        (void)ops->ensure_detail(s,ordinal);
    dictionary_diag_error(ops,a,stage,emitted);
    free(payload);
    free(original_path.data);
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);} return failure;
}

/* Explicit internal-link traversal. The LE resolves the word itself; this
 * worker only forwards the fixed BasicAux search shape, proves that the
 * candidate state and both revisions are fresh, and maps the resolving path
 * back to its previously published stable id. It never prepares, selects or
 * ensures a detail on its own, and any COMMIT/FORWARD is suppressed. */
int worker_dictionary_search_reply_version(host_session *s,uint32_t ordinal,
                                           const char *sourceId,const atok_text *word,
                                           uint32_t schema,
                                           const worker_dictionary_ops *ops)
{
    if(!s) return -2;
    atok_adapter *a=&s->ui;
    if(!ops->ordinary_session(s->id)||!a->focused||!a->visible||a->total<=0||
       a->ordinal!=(int)ordinal||a->page_count<=0||a->page_count>9||
       a->page_start<0||a->page_start>a->total||a->page_count>a->total-a->page_start||
       a->page_ordinal<=0||a->page_ordinal>a->page_count||
       a->ordinal!=a->page_start+a->page_ordinal) return -2;
    if(!word||word->length<1||word->length>256||!word->data||!ops->valid_text(word)) return -2;
    for(size_t i=0;i<word->length;i++) {
        uint32_t c=word->data[i];
        if(c<0x20||c==0x7f||c=='\\'||c==':'||c=='/') return -2;
    }
    int source_index=-1;
    int slot=worker_dictionary_identity_slot(s);
    if(slot<0||!worker_dictionary_parse_electronic_id(sourceId,&source_index)) return -2;
    /* Disabled/never-exported metadata paths are routing identities only and
     * must not become clickable sources. */
    if(!(dictionary_identity_published_mask(slot)&(1u<<source_index))||
       !dictionary_identity_path(slot,source_index)) return -2;
    const uint64_t before=ops->detail_state_hash(a);
    if(dictionary_identity_hash[slot]!=before) return -2;
    unsigned mr=a->electronic_metadata_revision,br=a->electronic_body_revision;
    uint32_t seq=dictionary_sequence(ops);
    IMText text={.encoding=UTF16_CODESET,.char_length=word->length};
    text.text.utf_chars=word->data;
    dictionary_query_begin();
    int rc=host_basic_dictionary_search(s->id,ordinal,seq,&text);
    dictionary_query_end();
    if(worker_dictionary_query_output_seen()) return -2;
    if(rc<0) return -1;
    if(ops->detail_state_hash(a)!=before||a->focused!=1||a->visible!=1||a->ordinal!=(int)ordinal) return -2;
    if(a->electronic_metadata_revision==mr||a->electronic_body_revision==br) return -1;
    if(!ops->text_equal(&a->electronic_heading,word)) return -1;
    const atok_text *body=atok_adapter_electronic_body(a);
    if(!body||!ops->valid_text(body)) return -1;
    unsigned resolved_mr=a->electronic_metadata_revision,resolved_br=a->electronic_body_revision;
    atok_text recovered_name={0};
    atok_text copied_name={0},copied_path={0},copied_body={0};
    const atok_text *name=NULL;
    int resolved=-1;
    int resolved_selected=-1;
    const atok_text *resolved_path=NULL;
    if(body->length) {
        int selected=a->electronic_selected;
        if(selected<0||selected>=a->electronic_count) return -1;
        resolved_selected=selected;
        /* A hit may only come from a provider the LE currently reports as raw
           enabled; a cached non-empty name/body must not hide a disabled slot. */
        if(!atok_adapter_electronic_raw_enabled(a,selected)) return -1;
        resolved_path=atok_adapter_electronic_path(a,selected);
        if(!resolved_path||!resolved_path->length||!ops->valid_text(resolved_path)) return -1;
        name=atok_adapter_electronic_name(a,selected);
        if(!name||!name->length) {
            if(ops->read_title(&recovered_name,resolved_path)) name=&recovered_name;
        }
        if(!name||!name->length||!ops->valid_text(name)) { free(recovered_name.data); return -1; }
        /* Initial metadata captures every configured path. A resolved path
           outside that set is unknown: fail closed instead of aliasing another
           dictionary's stable id onto it. */
        resolved=worker_dictionary_identity_index(slot,resolved_path);
        if(resolved<0) { free(recovered_name.data); return -1; }
        if(ops->copy_text(name,&copied_name)<0||ops->copy_text(resolved_path,&copied_path)<0||
           ops->copy_text(body,&copied_body)<0) {
            free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;
        }
    }
    unsigned char payload[WIRE_MAX-16];
    size_t n=0;
    wire_put(payload+n,schema);n+=4;
    wire_put(payload+n,ordinal);n+=4;
    if(n+4+2*word->length>WIRE_MAX-16){free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;}
    n+=ops->put_text(payload+n,word->data,word->length);
    if(body->length) {
        char idbuf[32]; int idn=snprintf(idbuf,sizeof(idbuf),"electronic:%d",resolved);
        if(idn<=0||(size_t)idn>=sizeof(idbuf)) { free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1; }
        UTFCHAR idunits[32]; for(int i=0;i<idn;i++) idunits[i]=(unsigned char)idbuf[i];
        if(n+4+2*(size_t)idn+4+2*copied_name.length+4+2*copied_body.length>WIRE_MAX-16){
            free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;
        }
        n+=ops->put_text(payload+n,idunits,(size_t)idn);
        n+=ops->put_text(payload+n,copied_name.data,copied_name.length);
        n+=ops->put_text(payload+n,copied_body.data,copied_body.length);
    } else {
        n+=ops->put_text(payload+n,NULL,0);
        n+=ops->put_text(payload+n,NULL,0);
        n+=ops->put_text(payload+n,NULL,0);
    }
    if(schema==2) {
        if(!body->length) {
            if(n+4>WIRE_MAX-16){free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;}
            wire_put(payload+n,0);n+=4;
        } else {
            size_t resource_budget=96u*1024u,raw_batch_calls=0,audio_total=0;
            char audio_id[32];int audio_idn=snprintf(audio_id,sizeof(audio_id),"electronic:%d",resolved);
            if(audio_idn<=0||(size_t)audio_idn>=sizeof(audio_id)||
               append_raw_resources(ops,s->id,&copied_path,&copied_body,payload,&n,&resource_budget,a,before,&raw_batch_calls,audio_id,&audio_total)<0) {
                free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -1;
            }
            const atok_text *current_body=atok_adapter_electronic_body(a);
            const atok_text *current_path=NULL;
            if(a->electronic_selected>=0&&a->electronic_selected<a->electronic_count)
                current_path=atok_adapter_electronic_path(a,a->electronic_selected);
            if(ops->detail_state_hash(a)!=before||a->focused!=1||a->visible!=1||a->ordinal!=(int)ordinal||
               a->electronic_selected!=resolved_selected||
               a->electronic_metadata_revision!=resolved_mr||a->electronic_body_revision!=resolved_br||
               !ops->text_equal(&a->electronic_heading,word)||!ops->text_equal(current_body,&copied_body)||
               !ops->text_equal(current_path,&copied_path)) {
                free(recovered_name.data);free(copied_name.data);free(copied_path.data);free(copied_body.data);return -2;
            }
        }
    }
    ops->send_message(W_DICTIONARY_SEARCH_REPLY,s->id,payload,(uint32_t)n);
    /* Only a successful hit publishes the resolved provider as a future
       clickable source. A miss leaves prior published ids untouched so old
       body links remain valid after a failed traversal. */
    if(body->length) dictionary_identity_published[slot]|=1u<<resolved;
    free(recovered_name.data);
    free(copied_name.data);free(copied_path.data);free(copied_body.data);
    return 0;
}

int worker_dictionary_current_span_reply(host_session *s,
                                         const worker_dictionary_ops *ops)
{
    atok_adapter *a=&s->ui;
    int valid=a->focused&&!a->visible&&!a->total&&!a->ordinal&&!a->page_count&&
        !a->page_ordinal&&!a->page_start&&a->preedit.length&&a->preedit_feedback;
    for(size_t i=0;valid&&i<a->preedit.length;i++) if(a->preedit_feedback[i]!=1) valid=0;
    if(!valid||!ops->valid_text(&a->preedit)) return -2;
    atok_text span_headword={0},original={0};
    const int initial_selected=a->electronic_selected;
    if(ops->copy_text(&a->preedit,&span_headword)<0)return -1;
    if(initial_selected>=0&&initial_selected<a->electronic_count&&
       atok_adapter_electronic_raw_enabled(a,initial_selected)) {
        const atok_text *initial_path=atok_adapter_electronic_path(a,initial_selected);
        if(initial_path&&ops->copy_text(initial_path,&original)<0){free(span_headword.data);return -1;}
    }
    unsigned char *payload=NULL;
    uint64_t before=ops->detail_state_hash(a);
    unsigned mr=a->electronic_metadata_revision,br=a->electronic_body_revision;
    int rc=-1;
    host_current_span_scope(s->id,1);
    const int ensure_rc=ops->ensure_page0(s->id,0);
    if(ensure_rc<0||ops->detail_state_hash(a)!=before||!a->focused||a->visible||
       a->total||a->ordinal||a->page_count||a->page_ordinal||a->page_start||
       a->electronic_metadata_revision==mr||a->electronic_body_revision==br||
        !ops->text_equal(&a->electronic_heading,&span_headword)) goto done;
    int count=atok_adapter_electronic_count(a),sel=a->electronic_selected;
    if(count<0||count>10||sel<0||sel>=count) goto done;
    atok_text names[10]={{0}},paths[10]={{0}}; int enabled[10]={0};
    for(int i=0;i<count;i++) {
        const atok_text *p=atok_adapter_electronic_path(a,i),*nm=atok_adapter_electronic_name(a,i);
        if(!p||!nm||!ops->valid_text(p)||!ops->valid_text(nm)) goto span_free;
        if(ops->copy_text(p,&paths[i])<0||ops->copy_text(nm,&names[i])<0) goto span_free;
        enabled[i]=atok_adapter_electronic_raw_enabled(a,i);
        if(enabled[i]&&!names[i].length)(void)ops->read_title(&names[i],&paths[i]);
    }
    if(!enabled[sel]||!paths[sel].length) goto span_free;
    if(!original.length&&ops->copy_text(&paths[sel],&original)<0)goto span_free;
    { int order[10]; atok_text nn[10],pp[10]; int ee[10];
      build_edict_order_internal(ops,paths,count,order);
      for(int i=0;i<count;i++){nn[i]=names[order[i]];pp[i]=paths[order[i]];ee[i]=enabled[order[i]];}
      for(int i=0;i<count;i++){names[i]=nn[i];paths[i]=pp[i];enabled[i]=ee[i];} }
    payload=malloc(WIRE_MAX-16); if(!payload)goto span_free;
    size_t n=0; wire_put(payload+n,1); n+=4;
    n+=ops->put_text(payload+n,span_headword.data,span_headword.length);
    size_t count_at=n; wire_put(payload+n,0); n+=4; uint32_t emitted=0;
    size_t budget=96u*1024u,raw_calls=0,audio_total=0;
    for(int i=0;i<count;i++) {
        if(!enabled[i]||!names[i].length||!paths[i].length) continue;
        int target=-1; for(int j=0;j<a->electronic_count;j++) if(ops->text_equal(&paths[i],&a->electronic_paths[j])){target=j;break;}
        if(target<0) goto span_payload_fail;
        if(a->electronic_selected!=target) {
            unsigned sm=a->electronic_metadata_revision,sb=a->electronic_body_revision;
            uint32_t seq=dictionary_sequence(ops); IMText pt={.encoding=UTF16_CODESET,.char_length=paths[i].length}; pt.text.utf_chars=paths[i].data;
            dictionary_query_begin();
            int sr=host_basic_dictionary_select(s->id,0,seq,target,&pt);
            dictionary_query_end();
            if(worker_dictionary_query_output_seen()||sr<0||ops->detail_state_hash(a)!=before||a->electronic_metadata_revision==sm||a->electronic_body_revision==sb||!ops->text_equal(&a->electronic_heading,&span_headword)||a->electronic_selected<0||a->electronic_selected>=a->electronic_count||!ops->text_equal(&paths[i],&a->electronic_paths[a->electronic_selected])) goto span_payload_fail;
        }
        const atok_text *body=atok_adapter_electronic_body(a);
        if(!body||!body->length||!ops->valid_text(body)||!ops->text_equal(&a->electronic_heading,&span_headword)) goto span_payload_fail;
        char id[32]; int idn=snprintf(id,sizeof id,"electronic:%d",i); UTFCHAR iu[32]; for(int k=0;k<idn;k++)iu[k]=(uint8_t)id[k];
        if(n+4+2*(size_t)idn+4+2*names[i].length+4+2*body->length+4>WIRE_MAX-16)goto span_payload_fail;
        atok_text ident={iu,(size_t)idn}; n+=ops->put_text(payload+n,ident.data,ident.length); n+=ops->put_text(payload+n,names[i].data,names[i].length); n+=ops->put_text(payload+n,body->data,body->length);
        atok_text bodycopy={0}; if(ops->copy_text(body,&bodycopy)<0)goto span_payload_fail;
        if(append_raw_resources(ops,s->id,&paths[i],&bodycopy,payload,&n,&budget,a,before,&raw_calls,id,&audio_total)<0){free(bodycopy.data);goto span_payload_fail;} free(bodycopy.data); emitted++;
    }
    { int restore=-1; for(int j=0;j<a->electronic_count;j++)if(ops->text_equal(&original,&a->electronic_paths[j])){restore=j;break;} if(restore<0)goto span_payload_fail;
      int already=a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&ops->text_equal(&original,&a->electronic_paths[a->electronic_selected]);
       if(!already){uint32_t seq=dictionary_sequence(ops);IMText pt={.encoding=UTF16_CODESET,.char_length=original.length};pt.text.utf_chars=original.data;unsigned sm=a->electronic_metadata_revision,sb=a->electronic_body_revision;dictionary_query_begin();int sr=host_basic_dictionary_select(s->id,0,seq,restore,&pt);dictionary_query_end();if(worker_dictionary_query_output_seen()||sr<0||ops->detail_state_hash(a)!=before||a->electronic_metadata_revision==sm||a->electronic_body_revision==sb||!ops->text_equal(&a->electronic_heading,&span_headword)||a->electronic_selected<0||a->electronic_selected>=a->electronic_count||!atok_adapter_electronic_raw_enabled(a,a->electronic_selected)||!ops->text_equal(&original,&a->electronic_paths[a->electronic_selected]))goto span_payload_fail;} }
    wire_put(payload+count_at,emitted);
    if(ops->detail_state_hash(a)!=before) goto span_payload_fail;
    ops->send_message(W_CURRENT_SPAN_REPLY,s->id,payload,(uint32_t)n);
    free(payload);rc=0;
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);}goto done;
 span_payload_fail:
    free(payload);payload=NULL;
 span_free:
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);}
    goto done;
done:
    /* Best-effort restoration is deliberately the final LE operation in the
       scope. Never reselect a slot that is no longer raw-enabled. */
    if(original.length) {
        int index=-1;
        for(int i=0;i<a->electronic_count;i++)
            if(atok_adapter_electronic_raw_enabled(a,i)&&
               ops->text_equal(&original,&a->electronic_paths[i])){index=i;break;}
        int already= a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
            ops->text_equal(&original,&a->electronic_paths[a->electronic_selected]);
        if(index>=0&&!already) {
            uint32_t seq=dictionary_sequence(ops);
            IMText pt={.encoding=UTF16_CODESET,.char_length=original.length};
            pt.text.utf_chars=original.data;
            unsigned sm=a->electronic_metadata_revision,sb=a->electronic_body_revision;
            dictionary_query_begin();
            int sr=host_basic_dictionary_select(s->id,0,seq,index,&pt);
            dictionary_query_end();
            if(worker_dictionary_query_output_seen()||sr<0||ops->detail_state_hash(a)!=before||
               a->electronic_metadata_revision==sm||a->electronic_body_revision==sb||
               !ops->text_equal(&a->electronic_heading,&span_headword)||
               a->electronic_selected!=index||
               !atok_adapter_electronic_raw_enabled(a,index)||
               !ops->text_equal(&original,&a->electronic_paths[index])) {
                rc=-1;free(payload);payload=NULL;
            }
        }
    }
    free(span_headword.data);free(original.data);
    host_current_span_scope(s->id,0);
    return rc;
}
