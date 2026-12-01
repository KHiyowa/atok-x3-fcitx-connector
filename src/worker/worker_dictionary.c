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
static int dictionary_query_depth;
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

/* The query scope is re-entrant: an enclosing dictionary operation may invoke
 * a nested one (for example a lookup/availability helper) while its own LE call
 * is still being observed. Only the outermost begin starts a new result and
 * only the outermost end closes suppression, so a nested scope can never hide
 * output already observed by its caller or re-enable COMMIT/FORWARD midway. */
void worker_dictionary_query_scope_begin(void)
{
    if(dictionary_query_depth==0) dictionary_query_output_seen=0;
    ++dictionary_query_depth;
}

void worker_dictionary_query_scope_end(void)
{
    /* Unbalanced extra ends are ignored rather than driving the depth negative
     * (which would make a later begin look nested). */
    if(dictionary_query_depth>0) --dictionary_query_depth;
}
static void dictionary_query_begin(void)
{ worker_dictionary_query_scope_begin(); }
static void dictionary_query_end(void)
{ worker_dictionary_query_scope_end(); }

int worker_dictionary_query_active(void)
{
    return dictionary_query_depth>0;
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
                                    size_t count,int require_base,atok_adapter *adapter,
                                    uint64_t state_before,size_t max_bytes,
                                    rawdic_result *decoded)
{
    if(!path||!path->data||!path->length||path->length>INT_MAX||
       path->length>SIZE_MAX/sizeof(UTFCHAR)||!keys||!count||
       count>RAWDIC_BATCH_KEYS||count>(AUX_WIRE_MAX_VALUES-5u)/2u||
       count>(INT_MAX-5)/2)return -1;
    rawdic_key requested[RAWDIC_BATCH_KEYS];
    size_t requested_count=0;int has_base=0;
    if(require_base) {
        for(size_t i=0;i<count;i++) {
            int duplicate=0;
            if(keys[i].type==4&&keys[i].key==0)has_base=1;
            for(size_t j=0;j<requested_count;j++)
                if(requested[j].type==keys[i].type&&requested[j].key==keys[i].key)
                    duplicate=1;
            if(!duplicate)requested[requested_count++]=keys[i];
        }
        if(!has_base) {
            if(requested_count>=RAWDIC_BATCH_KEYS)return -1;
            memmove(requested+1,requested,requested_count*sizeof(*requested));
            requested[0]=(rawdic_key){4,0};++requested_count;
        }
        count=requested_count;keys=requested;
    }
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
    int result=-1,scope=0,called=0,query_scope=0;
    if(ops->detail_state_hash(adapter)!=state_before||host_readonly_begin(0x8c200011u)<0)goto done;
    scope=1;called=1;
    dictionary_query_begin();
    query_scope=1;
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
    if(query_scope)dictionary_query_end();
    if(result<0)rawdic_result_free(decoded);
    free(path_copy);free(ints);return result;
}

static int append_decoded_resource_items(const worker_dictionary_ops *ops,
                                         const rawdic_result *decoded,
                                         unsigned char *payload,size_t *length,
                                         size_t *budget,uint32_t *resource_count,
                                         int dedupe_base,int *base_emitted)
{
    for(size_t i=0;i<decoded->count;i++){
        const rawdic_item *it=&decoded->items[i];
        int is_base=it->key.type==4&&it->key.key==0;
        if(dedupe_base&&is_base&&*base_emitted)continue;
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
        if(dedupe_base&&is_base)*base_emitted=1;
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
                                     uint32_t *resource_count,int require_base,
                                     int *base_emitted)
{
    if(*batch_calls>=RAWDIC_MAX_BATCH_CALLS)return 1;
    ++*batch_calls;
    rawdic_result decoded={0};
    int fetched=fetch_raw_resource_batch(ops,sid,path,keys,count,require_base,adapter,state_before,
                                         128u*1024u,&decoded);
    if(fetched<0)return -1;
    if(fetched==1){
        rawdic_result_free(&decoded);
        if(count==1){
            if(require_base&&
               !(keys[0].type==4&&keys[0].key==0)&&!*base_emitted) {
                const rawdic_key base={4,0};
                return append_raw_resource_range(ops,sid,path,&base,1,payload,length,budget,
                    adapter,state_before,batch_calls,resource_count,require_base,base_emitted);
            }
            if(ops->diag_enabled())fprintf(stderr,"dictionary resources result=omitted reason=decoded-resource-cap\n");
            return 0;
        }
        size_t left=count/2;
        int rc=append_raw_resource_range(ops,sid,path,keys,left,payload,length,budget,
                                         adapter,state_before,batch_calls,resource_count,
                                         require_base,base_emitted);
        if(rc!=0)return rc;
        return append_raw_resource_range(ops,sid,path,keys+left,count-left,payload,length,
                                         budget,adapter,state_before,batch_calls,resource_count,
                                         require_base,base_emitted);
    }
    int rc=append_decoded_resource_items(ops,&decoded,payload,length,budget,resource_count,
                                         require_base,base_emitted);
    rawdic_result_free(&decoded);return rc;
}

static int append_raw_resources(const worker_dictionary_ops *ops,uint32_t sid,
                                const atok_text *path,const atok_text *body,
                                unsigned char *payload,size_t *length,size_t *budget,
                                 atok_adapter *adapter,uint64_t state_before,
                                 size_t *batch_calls,const char *dictionary_id,
                                 size_t *audio_total,int require_base,
                                 worker_q26_tx_audio **staged_audio,
                                 uint32_t *staged_audio_count)
{
    rawdic_key keys[(AUX_WIRE_MAX_VALUES-5u)/2u],sound_keys[(AUX_WIRE_MAX_VALUES-5u)/2u];
    size_t count=0,sound_count=0;
    if(collect_resource_keys_split(body,keys,&count,sound_keys,&sound_count)<0||!count||count>(AUX_WIRE_MAX_VALUES-5)/2)return -1;
    if(*length>WIRE_MAX-16||WIRE_MAX-16-*length<4)return -1;
    size_t count_offset=*length;wire_put(payload+*length,0);*length+=4;
    uint32_t resource_count=0;
    size_t start=0;
    int base_emitted=0;
    while(start<count) {
        rawdic_key batch_keys[RAWDIC_BATCH_KEYS];
        size_t limit=require_base&&start>0?RAWDIC_BATCH_KEYS-1u:RAWDIC_BATCH_KEYS;
        size_t batch=count-start;if(batch>limit)batch=limit;
        memcpy(batch_keys,keys+start,batch*sizeof(*keys));start+=batch;
        int rc=append_raw_resource_range(ops,sid,path,batch_keys,batch,payload,length,budget,
                                         adapter,state_before,batch_calls,&resource_count,
                                         require_base,&base_emitted);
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
        int fetched=fetch_raw_resource_batch(ops,sid,path,&sound_keys[i],1,require_base,adapter,state_before,
                                             AUDIO_MAX_BYTES,&audio);
        if(fetched<0){
            rawdic_result_free(&audio);
            return -1;
        }
        if(fetched==0){
            rawdic_item *item=NULL;
            for(size_t j=0;j<audio.count;j++)
                if(audio.items[j].key.type==sound_keys[i].type&&
                   audio.items[j].key.key==sound_keys[i].key)item=&audio.items[j];
            if(item) {
                if((item->format==16||item->format==17)&&item->data_length&&
                   item->data_length<=AUDIO_MAX_BYTES&&
                   item->data_length<=AUDIO_MAX_BYTES*2u-*audio_total&&
                   *length<=WIRE_MAX-16-20){
                    if(staged_audio) {
                        if(!staged_audio_count||*staged_audio_count==UINT32_MAX||
#if SIZE_MAX <= UINT32_MAX
                           (size_t)(*staged_audio_count+1)>SIZE_MAX/sizeof(**staged_audio)) {
#else
                           0) {
#endif
                            rawdic_result_free(&audio);return -1;
                        }
                        worker_q26_tx_audio *next=realloc(*staged_audio,
                            (size_t)(*staged_audio_count+1)*sizeof(**staged_audio));
                        if(!next){rawdic_result_free(&audio);return -1;}
                        *staged_audio=next;
                        worker_q26_tx_audio *dst=&next[*staged_audio_count];
                        *dst=(worker_q26_tx_audio){.key=sound_keys[i].key,
                            .format=item->format,.length=item->data_length,
                            .data=malloc(item->data_length)};
                        if(!dst->data){rawdic_result_free(&audio);return -1;}
                        memcpy(dst->data,item->data,item->data_length);
                        ++*staged_audio_count;
                    } else if(ops->send_audio_chunks(sid,dictionary_id,
                        sound_keys[i].key,item->format,item->data,
                        item->data_length)!=0) {
                        rawdic_result_free(&audio);return -1;
                    }
                    size_t pos=*length;
                    wire_put(payload+pos,3);pos+=4;
                    wire_put(payload+pos,sound_keys[i].key);pos+=4;
                    wire_put(payload+pos,item->format);pos+=4;
                    wire_put(payload+pos,0);pos+=4;wire_put(payload+pos,0);pos+=4;
                    *length=pos;++resource_count;*audio_total+=item->data_length;
                }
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

/* The current-span display namespace is independent of LE slot ordering.
 * Preserve explicit profile order, but make unconfigured tail providers
 * deterministic by full private path (never by basename or transient slot). */
static void build_span_display_order(const worker_dictionary_ops *ops,
                                     const atok_text *paths,int count,int order[10])
{
    build_edict_order_internal(ops,paths,count,order);
    if(count<2)return;
    int explicit_path[10]={0};
    dicset_profile *profile=NULL;
    if(ops->read_profile&&ops->utf8_from_units&&ops->read_profile(&profile,host_native_mode())==0) {
        char *base[10]={0};
        int ok=1;
        for(int i=0;i<count;i++)if(edict_path_basename(ops,&paths[i],&base[i])<0)ok=0;
        static const char *const prefixes[2]={"日本語辞書","英語辞書"};
        for(int lang=0;ok&&lang<2;lang++)for(int slot=1;slot<=EDICT_PROFILE_SLOTS;slot++) {
            char key[64];const char *flag=NULL,*name=NULL;
            if(edict_slot_key(key,sizeof key,prefixes[lang],slot)<0)continue;
            int found=dicset_profile_edict_value(profile,key,&flag,&name);
            if(found<0){ok=0;break;}
            if(found>0||!name||!*name)continue;
            int match=-1,matches=0;
            for(int i=0;i<count;i++)if(base[i]&&!strcmp(base[i],name)){match=i;++matches;}
            if(matches==1)explicit_path[match]=1;
        }
        for(int i=0;i<count;i++)free(base[i]);
        dicset_profile_free(profile);
        if(!ok)memset(explicit_path,0,sizeof explicit_path);
    }
    /* Explicit providers already lead in profile order. Sort only the
     * remaining suffix so a raw slot rotation cannot change display IDs. */
    int first_tail=0;
    while(first_tail<count&&explicit_path[order[first_tail]])++first_tail;
    for(int i=first_tail;i<count;i++)for(int j=i+1;j<count;j++) {
        const atok_text *a=&paths[order[i]],*b=&paths[order[j]];
        size_t n=a->length<b->length?a->length:b->length;int cmp=0;
        for(size_t k=0;k<n;k++)if(a->data[k]!=b->data[k]){cmp=a->data[k]<b->data[k]?-1:1;break;}
        if(!cmp&&a->length!=b->length)cmp=a->length<b->length?-1:1;
        if(cmp>0){int t=order[i];order[i]=order[j];order[j]=t;}
    }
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
                append_raw_resources(ops,s->id,path,&body_copy,payload,&n,&resource_budget,a,before,&raw_batch_calls,audio_id,&audio_total,0,NULL,NULL)<0) {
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
        if(c<0x20||c==0x7f||c=='\\'||
           (c==':'&&!(i==2&&word->length>3&&word->data[0]==0x5206&&word->data[1]==0x985e))||
           c=='/') return -2;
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
                append_raw_resources(ops,s->id,&copied_path,&copied_body,payload,&n,&resource_budget,a,before,&raw_batch_calls,audio_id,&audio_total,0,NULL,NULL)<0) {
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

/* Collect schema-2 link resources only after the caller has restored the
 * captured display root. Audio chunks are emitted by the shared 108/109
 * resource collector before the caller emits type 116. The path remains an
 * owned path binding; dictionary_id is only the response/chunk identity. */
static int span_link_resources_collect(host_session *s,
    const atok_text *path,const atok_text *body,const char *dictionary_id,
    unsigned char *out,size_t capacity,size_t *length,
    worker_q26_tx_audio **staged_audio,uint32_t *staged_audio_count,
    const worker_dictionary_ops *ops)
{
    if(length)*length=0;
    if(!s||!path||!body||!dictionary_id||!out||!length||!ops||
       !ops->ordinary_session(s->id)||!ops->valid_text(path)||
       !path->length||!ops->valid_text(body)||!body->length||
       strlen(dictionary_id)!=12||strncmp(dictionary_id,"electronic:",11)||
       dictionary_id[11]<'0'||dictionary_id[11]>'9'||
        dictionary_id[12]!=0||capacity>WIRE_MAX-16||capacity<4||
        ((staged_audio==NULL)!=(staged_audio_count==NULL)))
        return -1;
    atok_adapter *a=&s->ui;
    if(!a->focused||a->electronic_selected<0||
       a->electronic_selected>=a->electronic_count||
       !atok_adapter_electronic_raw_enabled(a,a->electronic_selected)||
       !ops->text_equal(path,atok_adapter_electronic_path(a,a->electronic_selected))) {
        return -1;
    }
    uint64_t before=ops->detail_state_hash(a);
    rawdic_key keys[(AUX_WIRE_MAX_VALUES-5u)/2u];
    rawdic_key sounds[(AUX_WIRE_MAX_VALUES-5u)/2u];
    size_t key_count=0,sound_count=0;
    if(collect_resource_keys_split(body,keys,&key_count,sounds,&sound_count)<0) {
        return -1;
    }
    if((!key_count&&!sound_count)||
       (key_count==1&&keys[0].type==4&&keys[0].key==0&&!sound_count)) {
        wire_put(out,0);
        *length=4;
        return 0;
    }
    size_t n=0,budget=96u*1024u,batches=0,audio_total=0;
    IMText scoped_path={.encoding=UTF16_CODESET,.char_length=(int)path->length};
    scoped_path.text.utf_chars=path->data;
    host_current_span_scope(s->id,1);
    host_current_span_resource_scope(s->id,&scoped_path,1);
    int collect_rc=append_raw_resources(ops,s->id,path,body,out,&n,&budget,a,
                            before,&batches,dictionary_id,&audio_total,1,
                            staged_audio,staged_audio_count);
    host_current_span_resource_scope(s->id,NULL,0);
    host_current_span_scope(s->id,0);
    if(collect_rc<0) {
        return -1;
    }
    if(n>capacity||worker_dictionary_query_output_seen()||
       ops->detail_state_hash(a)!=before||
       !ops->text_equal(path,atok_adapter_electronic_path(a,a->electronic_selected)))
        return -1;
    *length=n;
    return 0;
}

int worker_dictionary_span_link_resources(host_session *s,
    const atok_text *path,const atok_text *body,const char *dictionary_id,
    unsigned char *out,size_t capacity,size_t *length,
    const worker_dictionary_ops *ops)
{
    return span_link_resources_collect(s,path,body,dictionary_id,out,capacity,
                                       length,NULL,NULL,ops);
}

void worker_dictionary_span_link_audio_free(worker_q26_tx_audio *audio,
                                             uint32_t count)
{
    if(!audio)return;
    for(uint32_t i=0;i<count;i++)free(audio[i].data);
    free(audio);
}

int worker_dictionary_span_link_resources_stage(host_session *s,
    const atok_text *path,const atok_text *body,const char *dictionary_id,
    unsigned char *out,size_t capacity,size_t *length,
    worker_q26_tx_audio **audio,uint32_t *audio_count,
    const worker_dictionary_ops *ops)
{
    if(audio)*audio=NULL;
    if(audio_count)*audio_count=0;
    if(!audio||!audio_count)return -1;
    worker_q26_tx_audio *owned=NULL;
    uint32_t count=0;
    int rc=span_link_resources_collect(s,path,body,dictionary_id,out,capacity,
                                       length,&owned,&count,ops);
    if(rc<0)worker_dictionary_span_link_audio_free(owned,count);
    else {*audio=owned;*audio_count=count;}
    return rc;
}

int worker_dictionary_span_link_send_audio(host_session *s,const char *id,
    const worker_q26_tx_audio *audio,uint32_t count,
    const worker_dictionary_ops *ops)
{
    if(!s||!id||strlen(id)!=12||strncmp(id,"electronic:",11)||
       id[11]<'0'||id[11]>'9'||id[12]||!ops||!ops->send_audio_chunks||
       (count&&!audio)||count>(AUX_WIRE_MAX_VALUES-5u)/2u)
        return -1;
    size_t total=0;
    for(uint32_t i=0;i<count;i++) {
        const worker_q26_tx_audio *item=&audio[i];
        if(!item->data||!item->length||
           item->length>AUDIO_MAX_BYTES||
           (item->format!=16&&item->format!=17)||
           item->length>AUDIO_MAX_BYTES*2u-total)return -1;
        total+=item->length;
        for(uint32_t j=0;j<i;j++)if(audio[j].key==item->key)return -1;
    }
    for(uint32_t i=0;i<count;i++)
        if(ops->send_audio_chunks(s->id,id,audio[i].key,audio[i].format,
                                  audio[i].data,audio[i].length)!=0)return -1;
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
    atok_text names[10]={{0}},paths[10]={{0}},selected_body={0};
    atok_text slot_paths[10]={{0}};
    uint32_t slot_ids[10]={0},selected_slot=UINT32_MAX;
    int enabled[10]={0};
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
        char id[32]; int idn=snprintf(id,sizeof id,"electronic:%u",emitted); UTFCHAR iu[32]; for(int k=0;k<idn;k++)iu[k]=(uint8_t)id[k];
        if(n+4+2*(size_t)idn+4+2*names[i].length+4+2*body->length+4>WIRE_MAX-16)goto span_payload_fail;
        atok_text ident={iu,(size_t)idn}; n+=ops->put_text(payload+n,ident.data,ident.length); n+=ops->put_text(payload+n,names[i].data,names[i].length); n+=ops->put_text(payload+n,body->data,body->length);
        atok_text bodycopy={0}; if(ops->copy_text(body,&bodycopy)<0)goto span_payload_fail;
        if(ops->text_equal(&paths[i],&original)) {
            if(ops->copy_text(body,&selected_body)<0) {
                free(bodycopy.data);
                goto span_payload_fail;
            }
            selected_slot=emitted;
        }
        slot_paths[emitted]=paths[i];
        slot_ids[emitted]=emitted;
        if(append_raw_resources(ops,s->id,&paths[i],&bodycopy,payload,&n,&budget,a,before,&raw_calls,id,&audio_total,0,NULL,NULL)<0){free(bodycopy.data);goto span_payload_fail;} free(bodycopy.data); emitted++;
    }
    { int restore=-1; for(int j=0;j<a->electronic_count;j++)if(ops->text_equal(&original,&a->electronic_paths[j])){restore=j;break;} if(restore<0)goto span_payload_fail;
      int already=a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&ops->text_equal(&original,&a->electronic_paths[a->electronic_selected]);
       if(!already){uint32_t seq=dictionary_sequence(ops);IMText pt={.encoding=UTF16_CODESET,.char_length=original.length};pt.text.utf_chars=original.data;unsigned sm=a->electronic_metadata_revision,sb=a->electronic_body_revision;dictionary_query_begin();int sr=host_basic_dictionary_select(s->id,0,seq,restore,&pt);dictionary_query_end();if(worker_dictionary_query_output_seen()||sr<0||ops->detail_state_hash(a)!=before||a->electronic_metadata_revision==sm||a->electronic_body_revision==sb||!ops->text_equal(&a->electronic_heading,&span_headword)||a->electronic_selected<0||a->electronic_selected>=a->electronic_count||!atok_adapter_electronic_raw_enabled(a,a->electronic_selected)||!ops->text_equal(&original,&a->electronic_paths[a->electronic_selected]))goto span_payload_fail;} }
     wire_put(payload+count_at,emitted);
     const atok_text *restored_body=atok_adapter_electronic_body(a);
     if(ops->detail_state_hash(a)!=before||
        !ops->text_equal(&a->electronic_heading,&span_headword))
         goto span_payload_fail;
     ops->send_message(W_CURRENT_SPAN_REPLY,s->id,payload,(uint32_t)n);
     /* Root publication is an optional continuation of the delivered 110,
      * not a precondition for showing it. In particular, the selected
      * provider can be absent from the displayed set because its name/path
      * was unavailable. Keep the old display behavior and simply do not
      * authorize q27 unless the selected 110 body was restored exactly. */
     int root_candidate=selected_slot<emitted&&restored_body&&
        restored_body->length&&selected_body.length&&
        ops->valid_text(restored_body)&&
        ops->text_equal(restored_body,&selected_body);
     if(root_candidate&&ops->publish_type22_root)
         (void)ops->publish_type22_root(s,slot_paths,slot_ids,emitted,
                                        selected_slot);
     free(selected_body.data);selected_body.data=NULL;
     free(payload);rc=0;
    for(int i=0;i<count;i++){free(names[i].data);free(paths[i].data);}goto done;
  span_payload_fail:
     free(selected_body.data);selected_body.data=NULL;
     free(payload);payload=NULL;
  span_free:
     free(selected_body.data);selected_body.data=NULL;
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

int worker_dictionary_current_span_cache_reply(host_session *s,
                                                const worker_dictionary_ops *ops)
{
    if(!s||!ops||!ops->valid_text||!ops->copy_text||!ops->text_equal||
       !ops->put_text||!ops->send_message||!ops->read_title) return -1;
    atok_adapter *a=&s->ui;
    if(!a->focused||a->visible||a->total||a->ordinal||a->page_count||
       a->page_ordinal||a->page_start||a->preedit.length<2||
       !ops->valid_text(&a->preedit)||!a->preedit_feedback||
       !atok_adapter_current_span_cache_fresh(a,1)) return -2;
    size_t span=0;
    while(span<a->preedit.length&&a->preedit_feedback[span]==1) ++span;
    if(!span||span==a->preedit.length) return -2;
    for(size_t i=span;i<a->preedit.length;i++) if(a->preedit_feedback[i]!=2)return -2;
    for(size_t i=0;i<a->preedit.length;i++) {
        uint16_t c=a->preedit.data[i];
        if(c>=0xd800&&c<=0xdbff) {
            if(i+1>=a->preedit.length||a->preedit.data[i+1]<0xdc00||
               a->preedit.data[i+1]>0xdfff||a->preedit_feedback[i]!=a->preedit_feedback[i+1])return -2;
            ++i;
        } else if(c>=0xdc00&&c<=0xdfff)return -2;
    }
    atok_text *lookup_prefix=&a->electronic_lookup_prefix;
    if(!lookup_prefix->length||!ops->valid_text(lookup_prefix)||lookup_prefix->length>span||
       memcmp(lookup_prefix->data,a->preedit.data,lookup_prefix->length*sizeof(UTFCHAR)))return -2;
    int selected=a->electronic_selected;
    int identity_slot=worker_dictionary_identity_slot(s);
    if(selected<0||selected>=a->electronic_count||selected>=10||
       !atok_adapter_electronic_raw_enabled(a,selected))return -2;
    const atok_text *name=atok_adapter_electronic_name(a,selected);
    const atok_text *path=atok_adapter_electronic_path(a,selected);
    const atok_text *body=atok_adapter_electronic_body(a);
    const atok_text *heading=&a->electronic_heading;
    const atok_text *prefix=&a->electronic_lookup_prefix;
    atok_text saved_name={0},saved_path={0},saved_body={0},saved_heading={0},saved_prefix={0};
    if(!name||!path||!body||!path->length||!body->length||
       !ops->valid_text(name)||!ops->valid_text(path)||!ops->valid_text(body)||
       !heading->length||!ops->valid_text(heading)||!ops->valid_text(prefix)||
       ops->copy_text(name,&saved_name)<0||ops->copy_text(path,&saved_path)<0||
       ops->copy_text(body,&saved_body)<0||ops->copy_text(heading,&saved_heading)<0||
       ops->copy_text(prefix,&saved_prefix)<0) {
        free(saved_name.data);free(saved_path.data);free(saved_body.data);
        free(saved_heading.data);free(saved_prefix.data);return -2;
    }
    name=&saved_name;path=&saved_path;body=&saved_body;
    int public_id=worker_dictionary_identity_index(identity_slot,&saved_path);
    if(public_id<0) {
        /* A published identity snapshot is authoritative. Falling back to the
         * current metadata order could alias a path that was not published. */
        if(identity_slot>=0&&identity_slot<HOST_SESSIONS&&
           dictionary_identity_count[identity_slot]>0) {
            free(saved_name.data);free(saved_path.data);free(saved_body.data);
            free(saved_heading.data);free(saved_prefix.data);return -2;
        }
        public_id=-1;
        if(ops->read_profile&&ops->utf8_from_units) {
            atok_text paths[10]={{0}};int order[10];
            for(int i=0;i<a->electronic_count;i++)paths[i]=a->electronic_paths[i];
            build_edict_order_internal(ops,paths,a->electronic_count,order);
            for(int i=0;i<a->electronic_count;i++)
                if(ops->text_equal(&saved_path,&paths[order[i]])){public_id=i;break;}
        }
    }
    if(public_id<0||public_id>=DICTIONARY_IDENTITY_MAX) {
        free(saved_name.data);free(saved_path.data);free(saved_body.data);
        free(saved_heading.data);free(saved_prefix.data);return -2;
    }
    unsigned metadata_revision=a->electronic_metadata_revision;
    unsigned body_revision=a->electronic_body_revision;
    unsigned key_generation=a->electronic_key_generation;
    int key_selected=a->electronic_key_selected;
    atok_text recovered={0};
    if(!saved_name.length) {
        if(ops->read_title(&recovered,&saved_path)!=1||!recovered.length||
           !ops->valid_text(&recovered)) { free(recovered.data);goto stale; }
        name=&recovered;
    } else name=&saved_name;
    atok_text title={0},id={0};
    title.data=calloc(span+1,sizeof(UTFCHAR));
    if(!title.data){free(recovered.data);goto failed;}
    memcpy(title.data,a->preedit.data,span*sizeof(UTFCHAR));title.length=span;
    char idbuf[32];int idlen=snprintf(idbuf,sizeof idbuf,"electronic:%d",public_id);
    UTFCHAR iddata[32];for(int i=0;i<idlen;i++)iddata[i]=(uint8_t)idbuf[i];
    id=(atok_text){iddata,(size_t)idlen};
    size_t n=4+4+2*title.length+4+4+2*id.length+4+2*name->length+
        4+2*body->length+4;
    if(n>WIRE_MAX-16){free(title.data);free(recovered.data);goto failed;}
    unsigned char *payload=malloc(WIRE_MAX-16);
    if(!payload){free(title.data);free(recovered.data);goto failed;}
    size_t off=0;wire_put(payload+off,1);off+=4;
    off+=ops->put_text(payload+off,title.data,title.length);
    wire_put(payload+off,1);off+=4;
    off+=ops->put_text(payload+off,id.data,id.length);
    off+=ops->put_text(payload+off,name->data,name->length);
    off+=ops->put_text(payload+off,body->data,body->length);
    size_t budget=96u*1024u,raw_calls=0,audio_total=0;
    uint64_t state_before=ops->detail_state_hash(a);
    char resource_id[32];
    int resource_id_length=snprintf(resource_id,sizeof resource_id,"electronic:%d",public_id);
    host_current_span_scope(s->id,1);
    IMText scoped_path={.encoding=UTF16_CODESET,.char_length=(int)saved_path.length};
    scoped_path.text.utf_chars=saved_path.data;
    host_current_span_resource_scope(s->id,&scoped_path,1);
    if(append_raw_resources(ops,s->id,&saved_path,&saved_body,payload,&off,&budget,a,
                            state_before,&raw_calls,resource_id,&audio_total,1,NULL,NULL)<0) {
        host_current_span_resource_scope(s->id,NULL,0);
        host_current_span_scope(s->id,0);
        free(payload);free(title.data);free(recovered.data);goto stale;
    }
    host_current_span_resource_scope(s->id,NULL,0);
    host_current_span_scope(s->id,0);
    (void)resource_id_length;
    if(ops->detail_state_hash(a)!=state_before) {
        free(payload);free(title.data);free(recovered.data);goto stale;
    }
    if(a->electronic_metadata_revision!=metadata_revision||
       a->electronic_body_revision!=body_revision||a->electronic_selected!=selected||
       a->electronic_key_generation!=key_generation||a->electronic_key_selected!=key_selected||
       !ops->text_equal(atok_adapter_electronic_name(a,selected),&saved_name)||
       !ops->text_equal(atok_adapter_electronic_path(a,selected),&saved_path)||
       !ops->text_equal(atok_adapter_electronic_body(a),&saved_body)||
       !ops->text_equal(&a->electronic_heading,&saved_heading)||
       !ops->text_equal(&a->electronic_lookup_prefix,&saved_prefix)) {
        free(payload);free(title.data);free(recovered.data);goto stale;
    }
    ops->send_message(W_CURRENT_SPAN_CACHE_REPLY,s->id,payload,(uint32_t)off);
    free(payload);free(title.data);free(recovered.data);
    free(saved_name.data);free(saved_path.data);free(saved_body.data);
    free(saved_heading.data);free(saved_prefix.data);return 0;
stale:
    free(saved_name.data);free(saved_path.data);free(saved_body.data);
    free(saved_heading.data);free(saved_prefix.data);return -2;
failed:
    free(saved_name.data);free(saved_path.data);free(saved_body.data);
    free(saved_heading.data);free(saved_prefix.data);return -1;
}
static int q26_tx_text_equal(const atok_text *a,const atok_text *b)
{
    return a&&b&&a->length==b->length&&
        (!a->length||(a->data&&b->data&&
         !memcmp(a->data,b->data,a->length*sizeof(UTFCHAR))));
}

static int q26_tx_valid_utf16(const atok_text *t)
{
    if(!t||!t->data||t->length>32768)return 0;
    for(size_t i=0;i<t->length;i++) {
        uint32_t c=t->data[i];
        if(!c)return 0;
        if(c>=0xd800&&c<=0xdbff) {
            if(++i>=t->length||t->data[i]<0xdc00||t->data[i]>0xdfff)return 0;
        } else if(c>=0xdc00&&c<=0xdfff)return 0;
    }
    return 1;
}

static int q26_tx_input_equal(const host_session *s,const host_correction_capture *c)
{
    const atok_adapter *a=&s->ui;
    return a->focused==c->focused&&a->caret==c->caret&&
        a->preedit.length==c->preedit.length&&a->preedit.data&&c->preedit.data&&
        !memcmp(a->preedit.data,c->preedit.data,c->preedit.length*sizeof(UTFCHAR))&&
        a->preedit_feedback&&c->feedback&&c->feedback_count==c->preedit.length&&
        !memcmp(a->preedit_feedback,c->feedback,c->feedback_count*sizeof(uint32_t))&&
        a->electronic_key_generation==c->key_generation&&
        a->electronic_key_selected==c->key_selected&&!a->electronic_key_active&&
        !a->visible&&!a->total&&!a->ordinal&&!a->page_count&&!a->page_ordinal&&!a->page_start&&
        a->electronic_count>0&&a->electronic_count<=HOST_CORRECTION_MAX_DICTS&&
        a->electronic_selected>=0&&a->electronic_selected<a->electronic_count;
}

/* Resolve the provider for a captured path in CURRENT metadata, every time,
 * by path only.  Ambiguous (two raw-enabled slots with the same path) or
 * absent resolution fails: never a saved raw index. */
static int q26_tx_resolve(const atok_adapter *a,const atok_text *path)
{
    int found=-1;
    if(!path||!path->length||!path->data)return -1;
    for(int i=0;i<a->electronic_count;i++) {
        if(!atok_adapter_electronic_raw_enabled(a,i))continue;
        if(!q26_tx_text_equal(atok_adapter_electronic_path(a,i),path))continue;
        if(found>=0)return -1;
        found=i;
    }
    return found;
}

static int q26_tx_allowed(const host_correction_capture *c,const atok_text *path)
{
    for(int i=0;i<c->allowed_count;i++)
        if(q26_tx_text_equal(&c->allowed_paths[i],path))return 1;
    return 0;
}

static int q26_tx_map_verify(host_correction_result v)
{
    switch(v) {
        case HOST_CORRECTION_EXACT:return WORKER_Q26_TX_OK;
        case HOST_CORRECTION_OUTPUT_SEEN:return WORKER_Q26_TX_OUTPUT_SEEN;
        case HOST_CORRECTION_INPUT_UNPROVEN:return WORKER_Q26_TX_UNPROVEN;
        case HOST_CORRECTION_DETAIL_ONLY:return WORKER_Q26_TX_DETAIL_ONLY;
        default:return WORKER_Q26_TX_INTERNAL;
    }
}

static void q26_tx_result_reset(worker_q26_tx_result *r)
{
    if(!r)return;
    free(r->title.data);
    for(uint32_t i=0;i<HOST_CORRECTION_MAX_DICTS;i++) {
        free(r->entries[i].owned_path.data);
        free(r->entries[i].name.data);
        free(r->entries[i].body.data);
        free(r->entries[i].resources);
        if(r->entries[i].audio) {
            for(uint32_t k=0;k<r->entries[i].audio_count;k++)
                free(r->entries[i].audio[k].data);
            free(r->entries[i].audio);
        }
    }
    memset(r,0,sizeof *r);
}

void worker_dictionary_correction_result_free(worker_q26_tx_result *result)
{
    q26_tx_result_reset(result);
}

static int q26_tx_blob_append_item(unsigned char *blob,size_t *length,
                                   const rawdic_item *it)
{
    if(!blob||!length||!it||it->text_length>(SIZE_MAX-20)/2||
       it->data_length>UINT32_MAX)return -1;
    size_t size=20+2*it->text_length;
    if(it->data_length>SIZE_MAX-size)return -1;
    size+=it->data_length;
    if(*length>WIRE_MAX-16||size>WIRE_MAX-16-*length)return -1;
    size_t p=*length;
    wire_put(blob+p,it->key.type);p+=4;
    wire_put(blob+p,it->key.key);p+=4;
    wire_put(blob+p,it->format);p+=4;
    wire_put(blob+p,(uint32_t)it->text_length);p+=4;
    for(size_t i=0;i<it->text_length;i++) {
        blob[p++]=(unsigned char)(it->text[i]>>8);
        blob[p++]=(unsigned char)it->text[i];
    }
    wire_put(blob+p,(uint32_t)it->data_length);p+=4;
    if(it->data_length)memcpy(blob+p,it->data,it->data_length);
    *length=p+it->data_length;
    return 0;
}

static void q26_tx_audio_free(worker_q26_tx_audio *audio,uint32_t count)
{
    for(uint32_t i=0;i<count;i++)free(audio[i].data);
    free(audio);
}

/* Schema-2 has one 96 KiB allowance per entry. Exhaustion/unsupported
 * resources are local omissions; they never consume another entry's budget. */
static int q26_tx_append_image_item(unsigned char *blob,size_t *length,
    size_t *budget,uint32_t *resource_count,uint32_t *omitted,int *base_emitted,
    const rawdic_item *item)
{
    int base=item->key.type==4&&item->key.key==0;
    if(base&&*base_emitted)return 0;
    if(item->key.type==3) {
        /* Image references cannot become inline audio declarations. */
        if(item->format==0||item->format==16||item->format==17||
           !item->data_length||!item->data||item->text_length) {
            ++*omitted;
            return 0;
        }
    }
    size_t before=*length;
    if(q26_tx_blob_append_item(blob,length,item)<0||
       *length-before>*budget) {
        *length=before;
        ++*omitted;
        return 0;
    }
    *budget-=*length-before;
    ++*resource_count;
    if(base)*base_emitted=1;
    return 0;
}

static int q26_tx_collect_entry_resources(const worker_dictionary_ops *ops,
    uint32_t sid,const atok_text *path,const atok_text *body,atok_adapter *adapter,
    uint64_t state_before,size_t *audio_total,size_t *batch_calls,
    worker_q26_tx_entry *e)
{
    rawdic_key keys[(AUX_WIRE_MAX_VALUES-5u)/2u];
    rawdic_key sounds[(AUX_WIRE_MAX_VALUES-5u)/2u];
    size_t count=0,sound_count=0;
    if(collect_resource_keys_split(body,keys,&count,sounds,&sound_count)<0||
       !count||count>(AUX_WIRE_MAX_VALUES-5u)/2u)return -1;
    if(count==1&&!sound_count)return 0;
    if(!ops->decode_rawdic)return -1;
    unsigned char *blob=malloc(WIRE_MAX-16);
    if(!blob)return -1;
    /* The 96 KiB blob budget is entry-local. It is deliberately not borrowed
     * from siblings, so one entry's large assets cannot omit another's. */
    size_t n=16,budget=96u*1024u;
    uint32_t resource_count=0,omitted=0;
    int base_emitted=0;
    for(size_t start=0;start<count;) {
        rawdic_key batch[RAWDIC_BATCH_KEYS];
        /* BASE must be re-authorized in every request. Since fetch prepends
         * BASE, at most seven non-BASE keys fit in one batch. */
        size_t max=RAWDIC_BATCH_KEYS-1u;
        size_t bn=count-start;
        if(bn>max)bn=max;
        memcpy(batch,keys+start,bn*sizeof(*batch));
        start+=bn;
        if(*batch_calls>=RAWDIC_MAX_BATCH_CALLS) {
            omitted+=(uint32_t)bn;
            continue;
        }
        ++*batch_calls;
        rawdic_result decoded={0};
        int fetched=fetch_raw_resource_batch(ops,sid,path,batch,bn,1,adapter,
            state_before,128u*1024u,&decoded);
        if(fetched<0){free(blob);return -1;}
        if(fetched==1) {
            /* Split an over-limit multi-key response until a single key is
             * isolated. Every retry is independently BASE-authorized. */
            rawdic_result_free(&decoded);
            for(size_t k=0;k<bn;k++) {
                if(*batch_calls>=RAWDIC_MAX_BATCH_CALLS) {
                    if(!(batch[k].type==4&&batch[k].key==0))++omitted;
                    continue;
                }
                ++*batch_calls;
                rawdic_result one={0};
                int one_fetched=fetch_raw_resource_batch(ops,sid,path,&batch[k],1,1,
                    adapter,state_before,128u*1024u,&one);
                if(one_fetched<0){free(blob);return -1;}
                if(one_fetched==1) {
                    if(!(batch[k].type==4&&batch[k].key==0))++omitted;
                } else {
                    for(size_t j=0;j<one.count;j++)
                        q26_tx_append_image_item(blob,&n,&budget,&resource_count,
                            &omitted,&base_emitted,&one.items[j]);
                }
                rawdic_result_free(&one);
            }
            continue;
        }
        for(size_t j=0;j<decoded.count;j++) {
            const rawdic_item *it=&decoded.items[j];
            /* A key shared with SOUND is not enough to classify the fetched
             * item: LE may resolve that key as an image. The item format
             * decides; q26_tx_append_image_item omits only audio formats.
             * This keeps ordinary and LIMIT-split paths equivalent. */
            q26_tx_append_image_item(blob,&n,&budget,&resource_count,&omitted,
                                     &base_emitted,it);
        }
        rawdic_result_free(&decoded);
        if(worker_dictionary_query_output_seen()||
           ops->detail_state_hash(adapter)!=state_before){free(blob);return -1;}
    }
    worker_q26_tx_audio *audio=sound_count?calloc(sound_count,sizeof(*audio)):NULL;
    if(sound_count&&!audio){free(blob);return -1;}
    uint32_t audio_count=0;
    for(size_t i=0;i<sound_count;i++) {
        if(*batch_calls>=RAWDIC_MAX_BATCH_CALLS){++omitted;continue;}
        ++*batch_calls;
        rawdic_result decoded={0};
        int fetched=fetch_raw_resource_batch(ops,sid,path,&sounds[i],1,1,adapter,
            state_before,AUDIO_MAX_BYTES,&decoded);
        if(fetched<0){q26_tx_audio_free(audio,audio_count);free(blob);return -1;}
        const rawdic_item *item=NULL;
        if(fetched==0)for(size_t j=0;j<decoded.count;j++)
            if(decoded.items[j].key.type==sounds[i].type&&
               decoded.items[j].key.key==sounds[i].key)item=&decoded.items[j];
        if(!item||!item->data||!item->data_length||
           item->data_length>AUDIO_MAX_BYTES||
           (item->format!=16&&item->format!=17)||
           item->data_length>AUDIO_MAX_BYTES*2u-*audio_total) {
            ++omitted;rawdic_result_free(&decoded);continue;
        }
        unsigned char *copy=malloc(item->data_length);
        if(!copy){rawdic_result_free(&decoded);q26_tx_audio_free(audio,audio_count);free(blob);return -1;}
        memcpy(copy,item->data,item->data_length);
        rawdic_item declaration={0};
        declaration.key=sounds[i];declaration.format=item->format;
        size_t before=n;
        if(q26_tx_blob_append_item(blob,&n,&declaration)<0||
           n-before>budget) {
            n=before;
            ++omitted;
            free(copy);
            rawdic_result_free(&decoded);
            continue;
        }
        budget-=n-before;
        audio[audio_count++]=(worker_q26_tx_audio){
            .key=sounds[i].key,.format=item->format,
            .length=item->data_length,.data=copy
        };
        *audio_total+=item->data_length;++resource_count;
        rawdic_result_free(&decoded);
    }
    if(!resource_count&&!omitted){q26_tx_audio_free(audio,audio_count);free(blob);return 0;}
    if(!omitted&&!base_emitted){q26_tx_audio_free(audio,audio_count);free(blob);return -1;}
    wire_put(blob,(uint32_t)n);wire_put(blob+4,omitted?2u:1u);
    wire_put(blob+8,omitted);wire_put(blob+12,resource_count);
    e->resources=blob;e->resources_size=n;e->resource_count=resource_count;
    e->audio=audio;e->audio_count=audio_count;
    return 0;
}

static int q26_tx_run(host_session *session,
    host_correction_capture *capture,uint32_t request_flags,
    const worker_dictionary_ops *ops,worker_q26_tx_result *result,
    int collect_resources)
{
    if(!result)return WORKER_Q26_TX_INTERNAL;
    memset(result,0,sizeof *result);
    if(!session||!capture||!ops)return WORKER_Q26_TX_INTERNAL;
    if(!ops->valid_text||!ops->copy_text||!ops->text_equal||!ops->read_title||
       !ops->read_profile||
       !ops->request_id||!ops->detail_state_hash||!ops->diag_enabled||
       !ops->utf8_from_units)
        return WORKER_Q26_TX_INTERNAL;
    /* The caller must hand over an EMPTY struct (a reused one is first
     * released with result_free).  Entry only zeroes; it never frees memory
     * the API does not own yet. */
    if(!capture->active||capture->session_id!=session->id)
        return WORKER_Q26_TX_STALE;
    if(request_flags&~WORKER_Q26_TX_FLAG_QUARANTINE_NOTICE)
        return WORKER_Q26_TX_STALE;
    if(worker_dictionary_query_active()) /* require a clean outer scope */
        return WORKER_Q26_TX_INTERNAL;

    atok_adapter *a=&session->ui;

    /* Pre-gate: adapter-visible input identity against the capture, before
     * touching LE at all.  Same-index/different-body is UNPROVEN. */
    if(!q26_tx_input_equal(session,capture))return WORKER_Q26_TX_UNPROVEN;
    if(a->electronic_metadata_revision<capture->metadata_revision||
       a->electronic_body_revision<capture->body_revision)
        return WORKER_Q26_TX_UNPROVEN;
    if(!q26_tx_text_equal(atok_adapter_electronic_path(a,a->electronic_selected),
                          &capture->original_path)||
       !q26_tx_text_equal(atok_adapter_electronic_body(a),&capture->original_body))
        return WORKER_Q26_TX_UNPROVEN;

    /* Provider set gate: every captured path must resolve 1:1 to exactly one
     * currently raw-enabled slot, and every currently raw-enabled slot must
     * belong to the captured set.  Changed or ambiguous sets fail closed. */
    int count=capture->allowed_count;
    if(count<1||count>HOST_CORRECTION_MAX_DICTS)return WORKER_Q26_TX_STALE;
    for(int i=0;i<count;i++) {
        if(q26_tx_resolve(a,&capture->allowed_paths[i])<0)
            return WORKER_Q26_TX_STALE;
    }
    for(int i=0;i<a->electronic_count;i++)
        if(atok_adapter_electronic_raw_enabled(a,i)&&
           !q26_tx_allowed(capture,atok_adapter_electronic_path(a,i)))
            return WORKER_Q26_TX_STALE;

    /* This is a schema-2 display-only identity namespace. Never borrow q19's
     * electronic:N ids or publication bits: those authorize link traversal. */
    int public_id[HOST_CORRECTION_MAX_DICTS];
    for(int i=0;i<count;i++) {
        public_id[i]=i;
        for(int j=0;j<i;j++)
            if(q26_tx_text_equal(&capture->allowed_paths[i],&capture->allowed_paths[j]))
                return WORKER_Q26_TX_STALE;
    }
    int order[HOST_CORRECTION_MAX_DICTS];
    build_span_display_order(ops,capture->allowed_paths,count,order);
    int ordered_id[HOST_CORRECTION_MAX_DICTS];
    for(int i=0;i<count;i++)ordered_id[order[i]]=i;
    for(int i=0;i<count;i++)public_id[i]=ordered_id[i];

    /* Display order: ascending public_id.  The selected provider never jumps
     * to the front. */
    int seq_order[HOST_CORRECTION_MAX_DICTS];
    for(int i=0;i<count;i++)seq_order[i]=i;
    for(int i=0;i<count;i++)
        for(int j=i+1;j<count;j++)
            if(public_id[seq_order[j]]<public_id[seq_order[i]])
                {int t=seq_order[i];seq_order[i]=seq_order[j];seq_order[j]=t;}

    dictionary_query_begin(); /* one outermost output scope for the whole transaction */
    const uint64_t state_before=ops->detail_state_hash(a);
    size_t audio_total=0,batch_calls=0;
    int primary=WORKER_Q26_TX_OK;
    uint32_t collected=0;
    for(int s=0;s<count;s++) {
        int i=seq_order[s];
        if(worker_dictionary_query_output_seen()){primary=WORKER_Q26_TX_OUTPUT_SEEN;break;}
        int slot=q26_tx_resolve(a,&capture->allowed_paths[i]);
        if(slot<0||!atok_adapter_electronic_raw_enabled(a,slot)||
           !q26_tx_text_equal(atok_adapter_electronic_path(a,slot),
                              &capture->allowed_paths[i]))
            {primary=WORKER_Q26_TX_STALE;break;}
        atok_text bodycopy={0},namecopy={0};
        if(a->electronic_selected==slot) {
            const atok_text *body=atok_adapter_electronic_body(a);
            if(!body||!body->length||!ops->valid_text(body))
                {primary=WORKER_Q26_TX_STALE;break;}
            if(ops->copy_text(body,&bodycopy)<0) {
                free(bodycopy.data);primary=WORKER_Q26_TX_INTERNAL;break;
            }
        } else {
            const atok_text *path=&capture->allowed_paths[i];
            IMText pt={.encoding=UTF16_CODESET,.char_length=(int)path->length};
            pt.text.utf_chars=path->data;
            uint32_t seq=dictionary_sequence(ops);
            int sr=host_correction_select(session,capture,seq,&pt);
            if(worker_dictionary_query_output_seen())
                {primary=WORKER_Q26_TX_OUTPUT_SEEN;break;}
            if(sr<0){primary=WORKER_Q26_TX_SELECT_FAILED;break;}
            /* LE may rotate dictionary slots while preserving the selected
             * index.  Resolve the provider identity again after every select;
             * the pre-select slot is not stable. */
            slot=q26_tx_resolve(a,path);
            if(slot<0){primary=WORKER_Q26_TX_SELECT_FAILED;break;}
            if(a->electronic_selected!=slot||
               !atok_adapter_electronic_raw_enabled(a,slot)||
               !q26_tx_text_equal(atok_adapter_electronic_path(a,slot),path)||
               !q26_tx_text_equal(&a->electronic_heading,&capture->original_heading)||
               a->electronic_key_generation!=capture->key_generation||
               a->electronic_key_selected!=capture->key_selected)
                {primary=WORKER_Q26_TX_SELECT_FAILED;break;}
            const atok_text *body=atok_adapter_electronic_body(a);
            if(!body||!body->length||!ops->valid_text(body))
                {primary=WORKER_Q26_TX_STALE;break;}
            if(ops->copy_text(body,&bodycopy)<0) {
                free(bodycopy.data);primary=WORKER_Q26_TX_INTERNAL;break;
            }
        }
        const atok_text *name=atok_adapter_electronic_name(a,slot);
        int title_recovered=0;
        if(name&&name->length&&ops->valid_text(name)) {
            if(ops->copy_text(name,&namecopy)<0) {
                free(bodycopy.data);free(namecopy.data);
                primary=WORKER_Q26_TX_INTERNAL;break;
            }
        } else {
            if(ops->read_title(&namecopy,atok_adapter_electronic_path(a,slot))!=1||
               !namecopy.length||!ops->valid_text(&namecopy))
                {free(bodycopy.data);free(namecopy.data);primary=WORKER_Q26_TX_STALE;break;}
            title_recovered=1;(void)title_recovered;
        }
        char id[16];
        int idn=snprintf(id,sizeof id,"span-only:%d",public_id[i]);
        if(idn<1||idn>=(int)sizeof id){free(bodycopy.data);free(namecopy.data);primary=WORKER_Q26_TX_INTERNAL;break;}
        worker_q26_tx_entry *e=&result->entries[collected];
        memcpy(e->public_id,id,(size_t)idn+1);
        if(ops->copy_text(&capture->allowed_paths[i],&e->owned_path)<0) {
            free(namecopy.data);free(bodycopy.data);
            primary=WORKER_Q26_TX_INTERNAL;break;
        }
        e->name=namecopy;e->body=bodycopy;e->resource_count=0;
        e->resources_size=0;e->resources=NULL;e->audio_count=0;e->audio=NULL;
        if(collect_resources) {
            host_current_span_scope(session->id,1);
            IMText resource_path={.encoding=UTF16_CODESET,
                .char_length=(int)e->owned_path.length};
            resource_path.text.utf_chars=e->owned_path.data;
            host_current_span_resource_scope(session->id,&resource_path,1);
            int collect_rc=q26_tx_collect_entry_resources(ops,session->id,
                &e->owned_path,&e->body,a,state_before,&audio_total,&batch_calls,e);
            host_current_span_resource_scope(session->id,NULL,0);
            host_current_span_scope(session->id,0);
            if(collect_rc<0){primary=WORKER_Q26_TX_INTERNAL;break;}
        }
        ++collected;
    }

    /* Restore is always attempted as the final LE operation whenever this
     * transaction entered the LE-active scope, whatever the failure class. */
    {
        const atok_text *selected_path=a->electronic_selected>=0&&a->electronic_selected<a->electronic_count?
            atok_adapter_electronic_path(a,a->electronic_selected):NULL;
        int already=a->electronic_selected>=0&&a->electronic_selected<a->electronic_count&&
            q26_tx_text_equal(selected_path,&capture->original_path);
        if(!already) {
            uint32_t seq=dictionary_sequence(ops);
            int rr=host_correction_restore(session,capture,seq);
            if(worker_dictionary_query_output_seen())
                primary=WORKER_Q26_TX_OUTPUT_SEEN;
            else if(rr<0&&primary!=WORKER_Q26_TX_UNPROVEN)
                primary=WORKER_Q26_TX_RESTORE_FAILED;
        }
        if(!q26_tx_text_equal(&a->electronic_lookup_prefix,
                              &capture->original_prefix)&&
           primary!=WORKER_Q26_TX_UNPROVEN&&primary!=WORKER_Q26_TX_OUTPUT_SEEN) {
            if(capture->original_prefix.length&&capture->original_prefix.data) {
            host_current_span_scope(session->id,1);
            IMText original={.encoding=UTF16_CODESET,
                .char_length=(int)capture->original_path.length};
            original.text.utf_chars=capture->original_path.data;
            host_current_span_resource_scope(session->id,&original,1);
            uint32_t prep_seq=dictionary_sequence(ops);
            int pr=host_correction_republish(session,capture,0,prep_seq);
            host_current_span_resource_scope(session->id,NULL,0);
            host_current_span_scope(session->id,0);
            if(worker_dictionary_query_output_seen())
                primary=WORKER_Q26_TX_OUTPUT_SEEN;
            else if(pr<0&&primary!=WORKER_Q26_TX_UNPROVEN)
                primary=WORKER_Q26_TX_RESTORE_FAILED;
            }
        }
        int output_seen=worker_dictionary_query_output_seen();
        /* Output is sticky and must suppress the result, but it must not hide
         * an independently unprovable input/selection state. Verify once
         * without the sticky override so an unsafe restore still quarantines. */
        host_correction_result v=host_correction_verify(session,capture,0);
        int mapped=q26_tx_map_verify(v);
        if(mapped!=WORKER_Q26_TX_OK&&mapped!=WORKER_Q26_TX_DETAIL_ONLY)
            primary=WORKER_Q26_TX_UNPROVEN;
        else if(output_seen)
            primary=WORKER_Q26_TX_OUTPUT_SEEN;
        else if(primary==WORKER_Q26_TX_OK&&mapped!=WORKER_Q26_TX_OK)primary=mapped;
    }
    dictionary_query_end(); /* outermost end; cleanup stays inside the scope */

    if(primary!=WORKER_Q26_TX_OK) {
        q26_tx_result_reset(result);
        return primary;
    }

    /* Title: the reverse-feedback span echo, taken from the capture, not from
     * live preedit. */
    size_t span=0;
    while(span<capture->feedback_count&&capture->feedback[span]==1u)++span;
    if(!span||span==capture->feedback_count) {
        q26_tx_result_reset(result);
        return WORKER_Q26_TX_STALE;
    }
    result->title=(atok_text){malloc(span*sizeof(UTFCHAR)),span};
    if(!result->title.data){q26_tx_result_reset(result);return WORKER_Q26_TX_INTERNAL;}
    memcpy(result->title.data,capture->preedit.data,span*sizeof(UTFCHAR));
    result->entry_count=collected;
    result->origin=1;
    result->reserved_omissions=0;
    if(result->entry_count<1||result->entry_count>HOST_CORRECTION_MAX_DICTS) {
        q26_tx_result_reset(result);
        return WORKER_Q26_TX_INTERNAL;
    }
    /* Bind the selected entry by the captured path, never by a mutable LE
     * slot/index. A missing or ambiguous binding is not safe to guess. */
    int selected=-1;
    for(uint32_t i=0;i<result->entry_count;i++) {
        if(!q26_tx_text_equal(&result->entries[i].owned_path,
                              &capture->original_path))continue;
        if(selected>=0) {
            q26_tx_result_reset(result);
            return WORKER_Q26_TX_INTERNAL;
        }
        selected=(int)i;
    }
    if(selected<0) {
        q26_tx_result_reset(result);
        return WORKER_Q26_TX_INTERNAL;
    }
    result->selected_index=(uint32_t)selected;
    return WORKER_Q26_TX_OK;
}

int worker_dictionary_correction_transaction(host_session *session,
    host_correction_capture *capture,uint32_t request_flags,
    const worker_dictionary_ops *ops,worker_q26_tx_result *result)
{
    return q26_tx_run(session,capture,request_flags,ops,result,0);
}

int worker_dictionary_correction_transaction_collect(host_session *session,
    host_correction_capture *capture,uint32_t request_flags,
    const worker_dictionary_ops *ops,worker_q26_tx_result *result)
{
    return q26_tx_run(session,capture,request_flags,ops,result,1);
}

int worker_dictionary_correction_render(const worker_q26_tx_result *result,
    unsigned char *payload,size_t cap,size_t *out)
{
    /* The old renderer emits the legacy schema-1 CURRENT_SPAN_CACHE shape.
     * Display-only transaction results must never be rendered through it. */
    if(!result||result->origin||!payload||!out||!result->entry_count||
       result->entry_count>HOST_CORRECTION_MAX_DICTS||
       !q26_tx_valid_utf16(&result->title))return -1;
    size_t need=4+4+2*result->title.length+4;
    for(uint32_t i=0;i<result->entry_count;i++) {
        const worker_q26_tx_entry *e=&result->entries[i];
        static const char prefix[]="electronic:";
        size_t idn=strnlen(e->public_id,sizeof e->public_id);
        if(idn!=12||strncmp(e->public_id,prefix,sizeof prefix-1)||
           e->public_id[11]<'0'||e->public_id[11]>'9'||e->public_id[12]||
           !e->name.data||!e->body.data||
           !q26_tx_valid_utf16(&e->name)||!q26_tx_valid_utf16(&e->body)||
           !q26_tx_valid_utf16(&result->title)||
            e->resource_count!=0||e->resources||e->resources_size||
            e->audio_count||e->audio)return -1;
        need+=4+2*idn+4+2*e->name.length+4+2*e->body.length+4+4;
    }
    if(need>cap||need>WIRE_MAX-16)return -1;
    size_t n=0;
    wire_put(payload+n,1);n+=4; /* schema 1 stays unchanged */
    wire_put(payload+n,(uint32_t)result->title.length);n+=4;
    for(size_t i=0;i<result->title.length;i++){payload[n]=(unsigned char)(result->title.data[i]>>8);payload[n+1]=(unsigned char)result->title.data[i];n+=2;}
    wire_put(payload+n,result->entry_count);n+=4;
    for(uint32_t i=0;i<result->entry_count;i++) {
        const worker_q26_tx_entry *e=&result->entries[i];
        size_t idn=strlen(e->public_id);
        wire_put(payload+n,(uint32_t)idn);n+=4;
        for(size_t k=0;k<idn;k++){payload[n]=0;payload[n+1]=(unsigned char)e->public_id[k];n+=2;}
        const atok_text *t[2]={&e->name,&e->body};
        for(int k=0;k<2;k++) {
            wire_put(payload+n,(uint32_t)t[k]->length);n+=4;
            for(size_t j=0;j<t[k]->length;j++){payload[n]=(unsigned char)(t[k]->data[j]>>8);payload[n+1]=(unsigned char)t[k]->data[j];n+=2;}
        }
        wire_put(payload+n,0);n+=4; /* resource_count: Stage 1 always 0 */
    }
    *out=n;
    return 0;
}

static size_t q26_tx_wire_text_size(const atok_text *text)
{
    return 4 + 2 * text->length;
}

static void q26_tx_wire_put_text(unsigned char *payload,size_t *offset,
                                 const atok_text *text)
{
    wire_put(payload+*offset,(uint32_t)text->length);
    *offset+=4;
    for(size_t i=0;i<text->length;i++) {
        payload[*offset]=(unsigned char)(text->data[i]>>8);
        payload[*offset+1]=(unsigned char)text->data[i];
        *offset+=2;
    }
}

static void q26_tx_wire_put_ascii(unsigned char *payload,size_t *offset,
                                  const char *text,size_t length)
{
    wire_put(payload+*offset,(uint32_t)length);
    *offset+=4;
    for(size_t i=0;i<length;i++) {
        payload[*offset]=0;
        payload[*offset+1]=(unsigned char)text[i];
        *offset+=2;
    }
}

static uint32_t q26_tx_blob_u32(const unsigned char *p)
{
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
           ((uint32_t)p[2]<<8)|p[3];
}

static int q26_tx_blob_utf16be_valid(const unsigned char *p,size_t units)
{
    if(units>32768)return 0;
    for(size_t i=0;i<units;i++) {
        uint16_t u=(uint16_t)(((uint16_t)p[2*i]<<8)|p[2*i+1]);
        if(!u)return 0;
        if(u>=0xd800&&u<=0xdbff) {
            if(++i>=units)return 0;
            uint16_t lo=(uint16_t)(((uint16_t)p[2*i]<<8)|p[2*i+1]);
            if(lo<0xdc00||lo>0xdfff)return 0;
        } else if(u>=0xdc00&&u<=0xdfff)return 0;
    }
    return 1;
}

static int q26_tx_resources_valid(const worker_q26_tx_entry *e,
                                  uint32_t *state,uint32_t *omitted,
                                  size_t *length)
{
    if(!e->resources) {
        if(e->resource_count||e->resources_size||e->audio_count||e->audio)
            return -1;
        *state=0;*omitted=0;*length=0;return 0;
    }
    const unsigned char *b=e->resources;
    size_t n=e->resources_size;
    if(n<16||n>WIRE_MAX-16||q26_tx_blob_u32(b)!=n)return -1;
    uint32_t s=q26_tx_blob_u32(b+4),o=q26_tx_blob_u32(b+8);
    uint32_t count=q26_tx_blob_u32(b+12);
    if(count!=e->resource_count||(s>2)||(s==0&&(count||o))||
       (s==1&&(!count||o))||(s==2&&!o))return -1;
    size_t p=16;int has_base=0;uint32_t declarations=0;
    for(uint32_t i=0;i<count;i++) {
        if(n-p<16)return -1;
        uint32_t type=q26_tx_blob_u32(b+p),key=q26_tx_blob_u32(b+p+4);
        uint32_t format=q26_tx_blob_u32(b+p+8),units=q26_tx_blob_u32(b+p+12);
        p+=16;
        if(units>(n-p)/2)return -1;
        if(!q26_tx_blob_utf16be_valid(b+p,units))return -1;
        p+=2*(size_t)units;
        if(n-p<4)return -1;
        uint32_t bytes=q26_tx_blob_u32(b+p);p+=4;
        if(bytes>n-p)return -1;
        int audio=type==3&&(format==16||format==17);
        if((type==1&&(key>255||format||bytes))||
           (type==2&&(key<1||key>3||format||bytes))||
           (type==3&&(units||!format||(audio&&bytes)||(!audio&&!bytes)))||
           (type==4&&(key||format||bytes))||type<1||type>4)return -1;
        size_t prior=16;
        for(uint32_t j=0;j<i;j++) {
            uint32_t prior_type=q26_tx_blob_u32(b+prior);
            uint32_t prior_key=q26_tx_blob_u32(b+prior+4);
            uint32_t prior_units=q26_tx_blob_u32(b+prior+12);
            prior+=16+2u*(size_t)prior_units;
            uint32_t prior_bytes=q26_tx_blob_u32(b+prior);
            prior+=4+prior_bytes;
            if(prior_type==type&&prior_key==key)return -1;
        }
        if(audio) {
            uint32_t matches=0;
            for(uint32_t k=0;k<e->audio_count;k++)
                if(e->audio&&e->audio[k].key==key&&e->audio[k].format==format)++matches;
            if(matches!=1)return -1;
            ++declarations;
        }
        if(type==4&&key==0)has_base=1;
        p+=bytes;
    }
    if(p!=n||declarations!=e->audio_count||
       (e->audio_count&&!e->audio)||(s==1&&count&&!has_base))return -1;
    for(uint32_t k=0;k<e->audio_count;k++) {
        const worker_q26_tx_audio *a=&e->audio[k];
        if(!a->data||!a->length||a->length>AUDIO_MAX_BYTES||
           (a->format!=16&&a->format!=17))return -1;
        for(uint32_t j=0;j<k;j++)if(e->audio[j].key==a->key)return -1;
    }
    *state=s;*omitted=o;*length=n-16;return 0;
}

int worker_dictionary_correction_render_schema2(
    const worker_q26_tx_result *result,unsigned char *payload,
    size_t cap,size_t *out)
{
    if(!result||result->origin!=1||!payload||!out||
       result->entry_count<1||
       result->entry_count>HOST_CORRECTION_MAX_DICTS||
       result->selected_index>=result->entry_count||
       result->reserved_omissions!=0||
       !result->title.length||!q26_tx_valid_utf16(&result->title))return -1;

    size_t need=12+q26_tx_wire_text_size(&result->title);
    uint32_t states[HOST_CORRECTION_MAX_DICTS]={0};
    uint32_t omissions[HOST_CORRECTION_MAX_DICTS]={0};
    size_t resource_lengths[HOST_CORRECTION_MAX_DICTS]={0};
    size_t audio_total=0;
    for(uint32_t i=0;i<result->entry_count;i++) {
        const worker_q26_tx_entry *e=&result->entries[i];
        char expected[32];
        int n=snprintf(expected,sizeof expected,"span-only:%u",i);
        size_t idn=strnlen(e->public_id,sizeof e->public_id);
        if(n<1||n>=(int)sizeof expected||idn!=(size_t)n||
           memcmp(e->public_id,expected,(size_t)n)||
           !e->owned_path.data||!e->owned_path.length||
           !q26_tx_valid_utf16(&e->owned_path)||
           !e->name.length||!e->body.length||
           !q26_tx_valid_utf16(&e->name)||!q26_tx_valid_utf16(&e->body)||
            q26_tx_resources_valid(e,&states[i],&omissions[i],
                                   &resource_lengths[i])<0)return -1;
        for(uint32_t k=0;k<e->audio_count;k++) {
            if(e->audio[k].length>AUDIO_MAX_BYTES*2u-audio_total)return -1;
            audio_total+=e->audio[k].length;
        }
        for(uint32_t j=0;j<i;j++)
            if(q26_tx_text_equal(&e->owned_path,
                                 &result->entries[j].owned_path))return -1;
        need+=4+2*idn;
        need+=q26_tx_wire_text_size(&e->name)+q26_tx_wire_text_size(&e->body);
        need+=12+resource_lengths[i];
    }
    if(need>cap||need>WIRE_MAX-16)return -1;

    size_t offset=0;
    wire_put(payload+offset,2);offset+=4;
    q26_tx_wire_put_text(payload,&offset,&result->title);
    wire_put(payload+offset,result->selected_index);offset+=4;
    wire_put(payload+offset,result->entry_count);offset+=4;
    for(uint32_t i=0;i<result->entry_count;i++) {
        const worker_q26_tx_entry *e=&result->entries[i];
        q26_tx_wire_put_ascii(payload,&offset,e->public_id,strlen(e->public_id));
        q26_tx_wire_put_text(payload,&offset,&e->name);
        q26_tx_wire_put_text(payload,&offset,&e->body);
        wire_put(payload+offset,states[i]);offset+=4;
        wire_put(payload+offset,e->resource_count);offset+=4;
        wire_put(payload+offset,omissions[i]);offset+=4;
        if(resource_lengths[i]) {
            memcpy(payload+offset,e->resources+16,resource_lengths[i]);
            offset+=resource_lengths[i];
        }
    }
    *out=offset;
    return 0;
}

int worker_dictionary_correction_send_audio(const host_session *session,
    const worker_q26_tx_result *result,const worker_dictionary_ops *ops)
{
    if(!session||!result||!ops||!ops->send_audio_chunks||result->origin!=1||
       !result->entry_count||result->entry_count>HOST_CORRECTION_MAX_DICTS)return -1;
    size_t total=0;
    for(uint32_t i=0;i<result->entry_count;i++) {
        const worker_q26_tx_entry *e=&result->entries[i];
        char expected[32];
        uint32_t state=0,omitted=0;
        size_t resource_length=0;
        int n=snprintf(expected,sizeof expected,"span-only:%u",i);
        if(n<1||n>=(int)sizeof expected||
           strnlen(e->public_id,sizeof e->public_id)!=(size_t)n||
           memcmp(e->public_id,expected,(size_t)n)||
           (e->audio_count&&!e->audio)||
           q26_tx_resources_valid(e,&state,&omitted,&resource_length)<0)
            return -1;
        (void)state;(void)omitted;(void)resource_length;
        for(uint32_t k=0;k<e->audio_count;k++) {
            const worker_q26_tx_audio *a=&e->audio[k];
            if(!a->data||!a->length||a->length>4u*1024u*1024u||
               (a->format!=16&&a->format!=17)||
               a->length>8u*1024u*1024u-total)return -1;
            total+=a->length;
        }
    }
    for(uint32_t i=0;i<result->entry_count;i++) {
        const worker_q26_tx_entry *e=&result->entries[i];
        for(uint32_t k=0;k<e->audio_count;k++) {
            const worker_q26_tx_audio *a=&e->audio[k];
            if(ops->send_audio_chunks(session->id,e->public_id,a->key,a->format,
                                      a->data,a->length)!=0)return -1;
        }
    }
    return 0;
}

#ifdef WORKER_DICTIONARY_TESTING
int worker_q26_tx_test_seed_identity(host_session *session,const atok_text *paths,
    int count,uint32_t published,const worker_dictionary_ops *ops)
{
    int slot=worker_dictionary_identity_slot(session);
    if(slot<0||!paths||count<1||count>DICTIONARY_IDENTITY_MAX||!ops||!ops->valid_text)
        return -1;
    dictionary_identity_capture(slot,paths,count,UINT64_C(7),published,ops);
    return dictionary_identity_count[slot]==count?0:-1;
}
#endif
