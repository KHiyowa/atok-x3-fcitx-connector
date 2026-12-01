/* Exercise the production collector against synthetic, reordering LE callbacks. */
#define _GNU_SOURCE
#include "../../src/ipc/rawdic_data.h"
static int fixture_rawdic_decode_reply(const uint32_t *,size_t,const aux_value *,size_t,
    const uint16_t *,size_t,const rawdic_key *,size_t,size_t,rawdic_result *);
static int rich_markup;
#define rawdic_decode_reply fixture_rawdic_decode_reply
#define WORKER_DICTIONARY_TESTING
#define atok_electronic_title_read fixture_electronic_title_read
#define main electronic_collection_worker_main
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#undef atok_electronic_title_read
#undef rawdic_decode_reply
#include <assert.h>

static int fixture_rawdic_decode_reply(const uint32_t *ints,size_t ni,const aux_value *values,size_t ns,
    const uint16_t *path,size_t length,const rawdic_key *keys,size_t count,size_t budget,rawdic_result *out)
{
    // Ordinary resources retain their old cap; the explicitly marked SOUND
    // source gets the separate, bounded audio decode allowance.
    assert(budget<=((rich_markup==5&&count==1&&keys[0].type==3&&keys[0].key==98)?
                   4u*1024u*1024u:128u*1024u));
    return rawdic_decode_reply(ints,ni,values,ns,path,length,keys,count,budget,out);
}

static host_session fixture;
static unsigned char reply_data[WIRE_MAX];
static uint32_t reply_size;
static uint32_t reply_type;
static const atok_text *search_word;
static int search_calls,search_fault;
static int fault, selected, calls;
static int ensure_calls, select_calls, empty_select_paths, last_select_index;
static int span_scope;
static int type22_host_capture_calls,type22_host_publish_calls;
static uint32_t type22_host_origin,type22_host_selected;
static int type22_host_invalidations;
static int type22_host_allowed_count_override,type22_host_publish_fail;
static int type22_host_expected_count=2,type22_expect_sparse;
void host_correction_clear(host_correction_capture *c)
{ if(c)memset(c,0,sizeof *c); }
int host_type22_capture_begin(host_session *s,host_correction_capture *c)
{
    assert(s==&fixture&&c);
    ++type22_host_capture_calls;
    c->active=1;c->capture_class=1;c->session_id=s->id;
    c->original_path=s->ui.electronic_paths[s->ui.electronic_selected];
    c->original_heading=s->ui.electronic_heading;
    c->original_body=s->ui.electronic_body;
    c->original_prefix=s->ui.electronic_lookup_prefix;
    if(type22_host_allowed_count_override)
        c->allowed_count=type22_host_allowed_count_override;
    else {
        c->allowed_count=0;
        for(int i=0;i<s->ui.electronic_count;i++)
            if(atok_adapter_electronic_raw_enabled(&s->ui,i))
                c->allowed_paths[c->allowed_count++]=s->ui.electronic_paths[i];
    }
    return 0;
}
int host_span_link_publish_type22_root(host_session *s,
        const host_correction_capture *c,const host_type22_publish_token *token,
        uint32_t origin,uint32_t selected,const IMText *paths,uint32_t count)
{
    assert(s==&fixture&&c&&token&&paths&&count==(uint32_t)type22_host_expected_count);
    assert(reply_type==W_CURRENT_SPAN_REPLY);
    assert((uint32_t)c->allowed_count==count);
    assert(token->magic==HOST_TYPE22_PUBLISH_TOKEN_MAGIC&&
           token->query_status==HOST_TYPE22_STATUS_OK&&token->render_succeeded&&
           token->audio_succeeded&&token->reply_succeeded);
    ++type22_host_publish_calls;type22_host_origin=origin;
    type22_host_selected=selected;
    for(uint32_t i=0;i<count;i++) {
        assert(paths[i].encoding==UTF16_CODESET&&paths[i].char_length==1);
        if(type22_expect_sparse)
            assert(paths[i].text.utf_chars[0]=='b');
        else assert(paths[i].text.utf_chars[0]==(UTFCHAR)('a'+i));
    }
    return type22_host_publish_fail?-1:0;
}
void host_span_link_invalidate(host_session *s)
{ assert(s==&fixture);++type22_host_invalidations; }
int host_span_link_lease_acquire(host_session *s,host_span_link_lease *lease)
{ assert(s==&fixture&&lease);lease->valid=1;return 0; }
void host_span_link_lease_clear(host_span_link_lease *lease)
{ if(lease)memset(lease,0,sizeof *lease); }
void host_current_span_scope(uint32_t sid,int active)
{ assert(sid==7);span_scope=active; }
static int logical_empty_name[2], logical_empty_path[2], logical_enabled[2];
static int recover_titles,recovery_reads;
static int raw_calls,raw_fault,leaked_commits;
static int span_fault;
static unsigned audio_chunks_received;
static int audio_large,audio_oversize;
static size_t audio_offsets[2];
static IMAuxDrawCallbackStruct raw_reply;
static int raw_ints[128];
static IMText raw_texts[160];
static UTFCHAR raw_style[128];
static UTFCHAR large_cmw[8][32002];
static void make_zero_cmw(UTFCHAR *units,size_t bytes)
{
    size_t payload=(bytes*8+14)/15;
    assert(payload+2<=32002);
    units[0]=(UTFCHAR)(0x1000+(bytes>>15));
    units[1]=(UTFCHAR)(0x1000+(bytes&0x7fff));
    for(size_t i=2;i<payload+2;++i)units[i]=0x1000;
}
void host_current_span_resource_scope(uint32_t id,const IMText *path,int active)
{ (void)id;(void)path;(void)active; }
static void make_one_byte_cmw(UTFCHAR *units,unsigned char byte)
{
    units[0]=0x1000;units[1]=0x1001;units[2]=0x1000;
    for(unsigned bit=0;bit<8;++bit)
        if((byte>>(7-bit))&1u)units[2]|=(UTFCHAR)(1u<<(14-bit));
}
int host_aux_get(uint32_t sid,int index,int ni,const int *ints,int ns,IMText *texts,
                 IMAuxDrawCallbackStruct **out) {
    assert(sid==7&&index==1&&ni>=7&&ns==1&&texts);
    assert((uint32_t)ints[2]==0x8c200011u&&ints[0]==ni&&ints[1]==1);
    int count=ints[4];assert(count>0&&ni==5+2*count&&count<=20);
    assert(host_readonly_begin(0xdeadbeefu)<0); /* Guard includes native call. */
    ++raw_calls;
    assert(texts[0].char_length==1);
    UTFCHAR path=texts[0].text.utf_chars[0];assert(path=='a'||path=='b');
    if(span_scope&&span_fault==1&&path=='b')return -1;
    raw_ints[0]=5+4*count;
    raw_ints[2]=(int)0x8c300011u;raw_ints[3]=0;raw_ints[4]=count;
    raw_texts[0]=texts[0];
    int cursor=1;
    for(int i=0;i<count;++i){
        int type=ints[5+2*i],key=ints[6+2*i];
        assert((type==1&&key==10)||(type==4&&key==0)||
               (type==3&&(key==97||key==98||key==99)));
        raw_ints[5+4*i]=type;raw_ints[6+4*i]=key;
        raw_ints[7+4*i]=0;raw_ints[8+4*i]=1;
        if(type==3){
            UTFCHAR *cmw=large_cmw[i];
            if(rich_markup==5 && key==98) {
                const unsigned char mp3[4]={0xff,0xf3,0x80,0};
                unsigned packed[3]={0};
                for(unsigned bit=0;bit<32;bit++)
                    packed[bit/15]|=((mp3[bit/8]>>(7-bit%8))&1u)<<(14-bit%15);
                if(audio_large) {
                    const size_t total=4u*1024u*1024u+(audio_oversize?1u:0u);
                    size_t remaining=total;unsigned segment=0;
                    raw_ints[7+4*i]=17;raw_ints[8+4*i]=(int)((total+49999)/50000);
                    while(remaining) {
                        const size_t bytes=remaining>50000?50000:remaining;
                        UTFCHAR *part=large_cmw[segment==0?0:remaining>50000?1:2];
                        make_zero_cmw(part,bytes);
                        if(!segment)for(int j=0;j<3;j++)part[j+2]=(UTFCHAR)(0x1000+packed[j]);
                        raw_texts[cursor]=(IMText){.encoding=UTF16_CODESET,.char_length=2+(bytes*8+14)/15};
                        raw_texts[cursor++].text.utf_chars=part;
                        remaining-=bytes;++segment;
                    }
                    continue;
                }
                cmw[0]=0x1000;cmw[1]=0x1004;
                for(int j=0;j<3;j++)cmw[j+2]=(UTFCHAR)(0x1000+packed[j]);
                raw_ints[7+4*i]=17;
                raw_texts[cursor]=(IMText){.encoding=UTF16_CODESET,.char_length=5};
                raw_texts[cursor++].text.utf_chars=cmw;
            }else if(key==99){
                /* Three independent 50,000-byte segments exceed the decoder cap. */
                make_zero_cmw(cmw,50000);
                raw_ints[7+4*i]=1;raw_ints[8+4*i]=3;
                for(int j=0;j<3;++j){
                    raw_texts[cursor]=(IMText){.encoding=UTF16_CODESET,.char_length=26669};
                    raw_texts[cursor++].text.utf_chars=cmw;
                }
            }else if(key==98){
                make_one_byte_cmw(cmw,0x42);
                raw_ints[7+4*i]=1;raw_ints[8+4*i]=1;
                raw_texts[cursor]=(IMText){.encoding=UTF16_CODESET,.char_length=3};
                raw_texts[cursor++].text.utf_chars=cmw;
            }else{
                make_zero_cmw(cmw,60000);
                raw_ints[7+4*i]=1;raw_ints[8+4*i]=1;
                raw_texts[cursor]=(IMText){.encoding=UTF16_CODESET,.char_length=32002};
                raw_texts[cursor++].text.utf_chars=cmw;
            }
            continue;
        }
        const char *style=type==1?"<EXT0A color=blue />":"";
        size_t length=strlen(style);for(size_t j=0;j<length;++j)raw_style[j]=(unsigned char)style[j];
        raw_texts[cursor]=(IMText){.encoding=UTF16_CODESET,.char_length=length};
        raw_texts[cursor++].text.utf_chars=raw_style;
    }
    raw_texts[cursor]=(IMText){.encoding=UTF16_CODESET};raw_ints[1]=cursor+1;
    if(raw_fault==1||(raw_fault==5&&raw_calls>=3))raw_ints[6]^=1;
    if(raw_fault==2)raw_texts[0].char_length=0;
    if(raw_fault==3)++fixture.ui.ordinal;
    raw_reply=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,
        5+4*count,raw_ints,cursor+1,raw_texts};
    *out=&raw_reply;return 0;
}
void host_aux_get_done(uint32_t sid) {
    assert(sid==7);
    assert(host_readonly_begin(0xdeadbeefu)<0); /* And borrowed-reply cleanup. */
    if(raw_fault==4||(raw_fault==6&&raw_calls>=3)){
        UTFCHAR word[]={'x'};IMText text={.encoding=UTF16_CODESET,.char_length=1,.text.utf_chars=word};
        output(&fixture,ATOK_COMMIT,&text);
    }
}
int fixture_electronic_title_read(const atok_text *path,atok_text *title) {
    ++recovery_reads;
    assert(path&&path->length==1&&path->data);
    assert(path->data[0]=='a'||path->data[0]=='b');
    if(!recover_titles)return 0;
    title->data=calloc(2,sizeof(UTFCHAR));assert(title->data);
    title->data[0]=path->data[0]=='a'?'A':'B';title->length=1;return 1;
}
host_session *host_slot(int index) { return index==0?&fixture:NULL; }
uint32_t wire_u32(const unsigned char *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n) {p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;}
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n) {
    if(type==102){++leaked_commits;return 0;}
    if(type==111) {
        assert(req==42&&sid==7&&n<=65536+256);
        const unsigned char *p=data;assert(wire_u32(p)==1);
        size_t off=8+2*wire_u32(p+4);
        assert(wire_u32(p+off)==98&&wire_u32(p+off+4)==17);
        if(audio_large) {
            const unsigned entry=p[8+2*(wire_u32(p+4)-1)+1]-'0';assert(entry<2);
            const size_t count=wire_u32(p+off+16);
            assert(wire_u32(p+off+8)==4194304&&wire_u32(p+off+12)==audio_offsets[entry]);
            assert(count>0&&count<=65536&&off+20+count==n);
            for(size_t j=0;j<count;j++) {
                const size_t at=audio_offsets[entry]+j;
                const unsigned char expected=at==0?0xff:at==1?0xf3:at==2?0x80:0;
                assert(p[off+20+j]==expected);
            }
            audio_offsets[entry]+=count;
        } else {
            assert(wire_u32(p+off+8)==4&&wire_u32(p+off+12)==0&&wire_u32(p+off+16)==4);
            assert(off+24==n&&memcmp(p+off+20,"\xff\xf3\x80\0",4)==0);
        }
        ++audio_chunks_received;return 0;
    }
    (void)fd;assert((type==108||type==109||type==110)&&req==42&&sid==7&&n<=sizeof(reply_data));
    reply_type=type;
    memcpy(reply_data,data,n);reply_size=n;return 0;
}
static IMText txt(UTFCHAR *s,unsigned n) {
    IMText t={.encoding=UTF16_CODESET,.char_length=n};t.text.utf_chars=s;return t;
}
static void publish(void) {
    UTFCHAR word[]={'w'},empty[]={0},names[2][2]={{'A',0},{'B',0}},paths[2][2]={{'a',0},{'b',0}};
    int first=selected,second=1-selected;
    IMText strings[5]={txt(empty,0),
        txt(names[first],logical_empty_name[first]?0:1),
        txt(paths[first],logical_empty_path[first]?0:1),
        txt(names[second],logical_empty_name[second]?0:1),
        txt(paths[second],logical_empty_path[second]?0:1)};
    int values[]={8,5,(int)0x8c100003u,0,2,0,logical_enabled[first],logical_enabled[second]};
    IMAuxDrawCallbackStruct aux={"jp.co.justsystem.atokx3.BasicAux",1,8,values,5,strings};
    assert(atok_adapter_instruction(&fixture.ui,IMM_AUX_DRAW_2,&aux)==1);
    UTFCHAR body[]={'b','o','d','y',(UTFCHAR)('A'+selected)};
    UTFCHAR markup[192];const char *ascii=rich_markup==2?
        "<EXT0A>synthetic rich text</EXT0A><IMG source=99 subst=\"fallback\" />":
        rich_markup==3?
        "<EXT0A>synthetic rich text</EXT0A><IMG source=98 /><IMG source=99 />":
        rich_markup==4?
        "<EXT0A>synthetic rich text</EXT0A><IMG source=97 /><IMG source=98 />":
        rich_markup==5?"<EXT0A>synthetic rich text</EXT0A><SOUND source=98 type=MP3 />":
        "<EXT0A>synthetic rich text</EXT0A>";
    size_t markup_length=strlen(ascii);
    for(size_t i=0;i<markup_length;++i)markup[i]=(unsigned char)ascii[i];
    IMText heading=search_word?txt(search_word->data,search_word->length):txt(word,1);
    IMText bodies[]={heading,txt(empty,0),txt(empty,0),txt(body,search_fault==4?0:5)};
    if(rich_markup)bodies[3]=txt(markup,(unsigned)markup_length);
    int body_values[]={7,4,(int)0x8c100004u,0,0,-1,1};
    aux=(IMAuxDrawCallbackStruct){"jp.co.justsystem.atokx3.BasicAux",1,7,body_values,4,bodies};
    assert(atok_adapter_instruction(&fixture.ui,IMM_AUX_DRAW_2,&aux)==1);
}
int host_basic_dictionary_search(uint32_t sid,uint32_t ordinal,uint32_t seq,IMText *word) {
    assert(sid==7&&ordinal==1&&seq&&word&&word->encoding==UTF16_CODESET);
    assert(search_word&&word->char_length==search_word->length);
    assert(!memcmp(word->text.utf_chars,search_word->data,word->char_length*sizeof(UTFCHAR)));
    ++search_calls;
    if(search_fault==3)return 0; /* No fresh notification is not a hit. */
    unsigned metadata_before=fixture.ui.electronic_metadata_revision;
    if(search_fault==8)logical_enabled[1]=0;
    selected=1;publish(); /* Reorders paths, resolves in another dictionary. */
    if(search_fault==1)output(&fixture,ATOK_COMMIT,NULL);
    if(search_fault==2)++fixture.ui.ordinal;
    if(search_fault==5)fixture.ui.electronic_heading.data[0]^=1;
    if(search_fault==6)fixture.ui.electronic_metadata_revision=metadata_before;
    if(search_fault==7)fixture.ui.electronic_paths[fixture.ui.electronic_selected].data[0]='c';
    return 0;
}
int host_basic_dictionary_prepare(uint32_t sid,uint32_t ordinal,uint32_t seq) {
    assert(sid==7&&ordinal==1&&seq);++calls;selected=0;publish();
    if(fault==1)output(&fixture,ATOK_COMMIT,NULL);
    if(fault==2)++fixture.ui.ordinal;
    return 0;
}
int host_basic_dictionary_select(uint32_t sid,uint32_t ordinal,uint32_t seq,int index,IMText *path) {
    assert(sid==7&&ordinal==(span_scope?0u:1u)&&seq&&path&&path->encoding==UTF16_CODESET);
    if(!path->char_length)++empty_select_paths;
    assert(path->char_length==1&&path->text.utf_chars);
    UTFCHAR c=path->text.utf_chars[0];
    assert(c=='a'||c=='b');
    assert(index>=0&&index<fixture.ui.electronic_count);
    assert(fixture.ui.electronic_paths[index].length==path->char_length);
    assert(!memcmp(fixture.ui.electronic_paths[index].data,path->text.utf_chars,
                   path->char_length*sizeof(UTFCHAR)));
    ++calls;++select_calls;last_select_index=index;
    selected=c=='b';publish();
    if(span_scope&&span_fault==2&&c=='b')return -1;
    if(span_scope&&span_fault==3&&c=='a'&&fixture.ui.electronic_body.length)
        fixture.ui.electronic_body.data[0]^=1;
    return 0;
}
int host_basic_dictionary_availability(uint32_t sid,uint32_t ordinal,uint32_t seq,IMAuxDrawCallbackStruct **reply) {
    (void)sid;(void)ordinal;(void)seq;(void)reply;return -1;
}
int host_ensure_detail(uint32_t sid,uint32_t ordinal) {
    assert(sid==7&&ordinal==(span_scope?0u:1u));++ensure_calls;
    if(span_scope)publish();
    return 0;
}
static void expect_text(size_t *offset,const char *s) {
    size_t n=strlen(s);assert(wire_u32(reply_data+*offset)==n);*offset+=4;
    for(size_t i=0;i<n;i++){assert(reply_data[*offset]==0&&reply_data[*offset+1]==(unsigned char)s[i]);*offset+=2;}
}
static void expect_retained_resources(size_t *offset,int include_large,int include_small)
{
    assert(wire_u32(reply_data+*offset)==(uint32_t)(2+include_large+include_small));*offset+=4;
    int items=2+include_large+include_small;
    for(int i=0;i<items;++i){
        uint32_t type=wire_u32(reply_data+*offset),key=wire_u32(reply_data+*offset+4);
        uint32_t format=wire_u32(reply_data+*offset+8);*offset+=12;
        size_t image_size=0;unsigned char first_byte=0;
        if(i==0){
            assert(type==4&&key==0&&format==0);expect_text(offset,"");
        }else if(i==1){
            assert(type==1&&key==10&&format==0);expect_text(offset,"<EXT0A color=blue />");
        }else{
            uint32_t image_key=include_large&&i==2?97:98;
            image_size=image_key==97?60000:1;
            first_byte=image_key==97?0:0x42;
            assert(type==3&&key==image_key&&format==1);
            expect_text(offset,"");
        }
        uint32_t data_length=wire_u32(reply_data+*offset);*offset+=4;
        if(type==3){
            assert(data_length==image_size&&data_length>0&&reply_data[*offset]==first_byte);
            if(key==97)for(uint32_t b=0;b<data_length;++b)assert(reply_data[*offset+b]==0);
            *offset+=data_length;
        }
        else assert(data_length==0);
    }
}
static void base_reset(void) {
    atok_adapter_destroy(&fixture.ui);
    memset(&fixture,0,sizeof(fixture));
    fixture.id=7;atok_adapter_init(&fixture.ui,output,&fixture);
    fixture.ui.focused=fixture.ui.visible=1;
    fixture.ui.total=fixture.ui.ordinal=fixture.ui.page_count=fixture.ui.page_ordinal=1;
    UTFCHAR *word=malloc(sizeof(*word));assert(word);*word='w';
    fixture.ui.candidates[0]=(atok_text){word,1};
    peer=1;request_id=42;gui_role[0]=ROLE_NORMAL;
    reply_size=0;fault=0;selected=0;calls=0;ensure_calls=0;select_calls=0;
    empty_select_paths=0;last_select_index=-1;
    logical_empty_name[0]=logical_empty_name[1]=0;
    logical_empty_path[0]=logical_empty_path[1]=0;
    logical_enabled[0]=logical_enabled[1]=1;
    recover_titles=0;recovery_reads=0;
    search_word=NULL;search_calls=search_fault=0;reply_type=0;
    rich_markup=raw_calls=raw_fault=leaked_commits=0;
}
static void expect_only_second(void) {
    assert(wire_u32(reply_data)==1&&wire_u32(reply_data+4)==1);
    size_t offset=8;expect_text(&offset,"w");assert(wire_u32(reply_data+offset)==1);offset+=4;
    expect_text(&offset,"electronic:1");expect_text(&offset,"B");expect_text(&offset,"bodyB");
    assert(offset==reply_size);
}
static void expect_empty_reply(void) {
    assert(wire_u32(reply_data)==1&&wire_u32(reply_data+4)==1);
    size_t offset=8;expect_text(&offset,"w");assert(wire_u32(reply_data+offset)==0);offset+=4;
    assert(offset==reply_size);
}
static void expect_diagnostics(int empty,int failing,int enabled,const char *expected) {
    base_reset();
    if(empty)logical_empty_name[0]=logical_empty_name[1]=1;
    fault=failing?2:0;
    ipc_diag=enabled;
    FILE *capture=tmpfile();assert(capture);
    int saved=dup(STDERR_FILENO);assert(saved>=0);
    assert(dup2(fileno(capture),STDERR_FILENO)>=0);
    int rc=dictionary_reply(&fixture,1);
    assert(failing?rc<0:rc==0);
    fflush(stderr);assert(dup2(saved,STDERR_FILENO)>=0);close(saved);
    rewind(capture);char log[4096]={0};size_t n=fread(log,1,sizeof(log)-1,capture);
    assert(!ferror(capture));fclose(capture);
    if(enabled)assert(strstr(log,expected));else assert(n==0);
    assert(!strstr(log,"bodyA")&&!strstr(log,"bodyB")&&!strstr(log,"electronic:0"));
    ipc_diag=0;
}
int main(void) {
    {
        uint16_t classification[]={0x5206,0x985e,':',0x5730,0x540d};
        uint16_t ordinary_colon[]={'a',':','b'};
        uint16_t extra_colon[]={0x5206,0x985e,':',0x5730,':',0x540d};
        uint16_t prefix_only[]={0x5206,0x985e,':'};
        atok_text word={classification,5};
        assert(valid_search_word(&word));
        word.data=ordinary_colon;word.length=3;assert(!valid_search_word(&word));
        word.data=extra_colon;word.length=6;assert(!valid_search_word(&word));
        word.data=prefix_only;word.length=3;assert(!valid_search_word(&word));
        word.data=classification;word.length=3;assert(!valid_search_word(&word));
    }
    {
        unsigned char q22_v1[4],q22_v2[8],q22_short[4];
        wire_put(q22_v1,1);
        wire_put(q22_v2,2);wire_put(q22_v2+4,1);
        set_notice_capability(7,1);
        assert(current_span_request_decode(7,q22_v1,sizeof q22_v1)==0&&
               quarantine_notice_capable(7));
        wire_put(q22_v2,1);
        assert(current_span_request_decode(7,q22_v2,sizeof q22_v2)<0&&
               quarantine_notice_capable(7));
        wire_put(q22_v2,2);
        assert(current_span_request_decode(7,q22_v1,3)<0&&
               quarantine_notice_capable(7));
        wire_put(q22_short,2);
        assert(current_span_request_decode(7,q22_short,sizeof q22_short)<0&&
               quarantine_notice_capable(7));
        wire_put(q22_v2+4,0);
        assert(current_span_request_decode(7,q22_v2,sizeof q22_v2)==0&&
               !quarantine_notice_capable(7));
        wire_put(q22_v2+4,1);
        assert(current_span_request_decode(7,q22_v2,sizeof q22_v2)==0&&
               quarantine_notice_capable(7));
        wire_put(q22_v2+4,2);
        assert(current_span_request_decode(7,q22_v2,sizeof q22_v2)<0&&
               quarantine_notice_capable(7));
        wire_put(q22_v2+4,0);
    }
    /* subst is fallback text, NOT permission to skip resource retrieval.
       Attribute parsing must not confuse quoted text with resource ids. */
    {
        const char *source="<EXT0A>x</EXT0A><I3>x</I3>"
            "<IMG source=17 xsource1=18 xsource2=19 subst=\"fallback source=23 > text\" />"
            "<IMG source=17 subst=\"again\" /><img source=20 subst=\"lowercase\" />";
        uint32_t units=0;uint16_t *body=utf8_to_units(source,&units);assert(body);
        atok_text text={body,units};rawdic_key keys[32];size_t count=0;
        assert(collect_resource_keys(&text,keys,&count)==0&&count==7);
        const rawdic_key expected[]={{4,0},{1,10},{2,3},{3,17},{3,18},{3,19},{3,20}};
        for(size_t i=0;i<7;++i){
            int seen=0;
            for(size_t j=0;j<count;++j){
                if(keys[j].type==expected[i].type&&keys[j].key==expected[i].key)seen=1;
            }
            assert(seen);
        }
        free(body);
        source="<I3INVALID>x</I3INVALID><IMGBAD source=17 /><A href=\"source=18\">x</A>";
        body=utf8_to_units(source,&units);assert(body);text=(atok_text){body,units};
        assert(collect_resource_keys(&text,keys,&count)==0&&count==1);free(body);
        source="<EXT01>one<EXT02>combined</EXT02>base</EXT01><IMG source=-17 />";
        body=utf8_to_units(source,&units);assert(body);text=(atok_text){body,units};
        assert(collect_resource_keys(&text,keys,&count)==0);
        int composed=0,signed_key=0;
        for(size_t i=0;i<count;++i){
            if(keys[i].type==1&&keys[i].key==3)composed=1;
            if(keys[i].type==3&&keys[i].key==(uint32_t)-17)signed_key=1;
        }
        assert(composed&&signed_key);free(body);
        /* SOUND has its own source, but none of IMG's alternate source ids.
           Quoted fallback text and similarly named tags are not resources. */
        source="<SOUND source=61 /><SOUND source=\"61\" />"
            "<sound source=-17 xsource1=62 vsource=63 subst=\"source=64\" />"
            "<SOUNDXYZ source=65 /><A href=\"source=66\">text</A>";
        body=utf8_to_units(source,&units);assert(body);text=(atok_text){body,units};
        assert(collect_resource_keys(&text,keys,&count)==0&&count==3);
        int first_sound=0,signed_sound=0;
        for(size_t i=0;i<count;++i){
            if(keys[i].type==3&&keys[i].key==61)first_sound=1;
            if(keys[i].type==3&&keys[i].key==(uint32_t)-17)signed_sound=1;
        }
        assert(first_sound&&signed_sound);free(body);
    }
    base_reset();
    assert(dictionary_reply(&fixture,1)==0&&calls==3&&selected==0&&ensure_calls==1);
    assert(select_calls==2&&empty_select_paths==0&&last_select_index==1);
    assert(wire_u32(reply_data)==1&&wire_u32(reply_data+4)==1);
    size_t offset=8;expect_text(&offset,"w");assert(wire_u32(reply_data+offset)==2);offset+=4;
    expect_text(&offset,"electronic:0");expect_text(&offset,"A");expect_text(&offset,"bodyA");
    expect_text(&offset,"electronic:1");expect_text(&offset,"B");expect_text(&offset,"bodyB");
    assert(offset==reply_size);
    for(fault=1;fault<=2;fault++) {
        reply_size=0;fixture.ui.ordinal=1;
        assert(dictionary_reply(&fixture,1)<0&&reply_size==0);
    }
    // A valid second slot must still be emitted when the first name is empty.
    // Restore the first slot only when it is currently enabled; otherwise
    // leave the valid second-slot body selected.
    for(int raw=0;raw<=1;raw++) {
        base_reset();logical_empty_name[0]=1;logical_enabled[0]=raw;
        assert(dictionary_reply(&fixture,1)==0);
        assert(calls==(raw?3:2)&&selected==(raw?0:1)&&select_calls==(raw?2:1)&&empty_select_paths==0&&ensure_calls==1);
        expect_only_second();
    }
    // Same for a missing path: it is not addressable, so it must not be
    // restored or substituted with another slot's path/body.
    for(int raw=0;raw<=1;raw++) {
        base_reset();logical_empty_path[0]=1;logical_enabled[0]=raw;
        assert(dictionary_reply(&fixture,1)==0);
        assert(calls==2&&selected==1&&select_calls==1&&empty_select_paths==0&&ensure_calls==1);
        expect_only_second();
    }
    // All-empty metadata still yields one successful reply with count 0 and
    // restores the fixed homonym ensure (14); it must not fail the engine.
    base_reset();
    logical_empty_name[0]=logical_empty_name[1]=1;
    logical_empty_path[0]=logical_empty_path[1]=1;
    assert(dictionary_reply(&fixture,1)==0);
    assert(calls==1&&select_calls==0&&empty_select_paths==0&&ensure_calls==1);
    expect_empty_reply();
    // Missing notification names do not suppress usable dictionaries when the
    // actual title can be recovered from a validated read-only DRT header.
    base_reset();logical_empty_name[0]=1;recover_titles=1;
    assert(dictionary_reply(&fixture,1)==0&&recovery_reads==1);
    size_t recovered=8;expect_text(&recovered,"w");
    assert(wire_u32(reply_data+recovered)==2);recovered+=4;
    expect_text(&recovered,"electronic:0");expect_text(&recovered,"A");expect_text(&recovered,"bodyA");
    expect_text(&recovered,"electronic:1");expect_text(&recovered,"B");expect_text(&recovered,"bodyB");
    assert(recovered==reply_size&&ensure_calls==1&&empty_select_paths==0);
    base_reset();logical_empty_name[0]=logical_empty_name[1]=1;recover_titles=1;
    assert(dictionary_reply(&fixture,1)==0&&recovery_reads==2);
    recovered=8;expect_text(&recovered,"w");
    assert(wire_u32(reply_data+recovered)==2);recovered+=4;
    expect_text(&recovered,"electronic:0");expect_text(&recovered,"A");expect_text(&recovered,"bodyA");
    expect_text(&recovered,"electronic:1");expect_text(&recovered,"B");expect_text(&recovered,"bodyB");
    assert(recovered==reply_size&&ensure_calls==1&&empty_select_paths==0);
    base_reset();logical_empty_name[0]=logical_empty_name[1]=1;
    assert(dictionary_reply(&fixture,1)==0&&recovery_reads==2&&select_calls==0&&ensure_calls==1);
    expect_empty_reply();
    base_reset();logical_empty_name[0]=1;logical_enabled[0]=0;recover_titles=1;
    assert(dictionary_reply(&fixture,1)==0&&recovery_reads==0);expect_only_second();
    base_reset();logical_empty_name[0]=logical_empty_path[0]=1;recover_titles=1;
    assert(dictionary_reply(&fixture,1)==0&&recovery_reads==0);expect_only_second();
    expect_diagnostics(0,0,0,"");
    expect_diagnostics(0,0,1,"dictionary query result=ok count=2 emitted=2");
    expect_diagnostics(1,0,1,"dictionary query result=ok count=2 emitted=0");
    expect_diagnostics(0,1,1,"dictionary query result=error stage=prepare");
    /* A previous candidate can leave slot 1 selected. Preparing a no-hit
       candidate resets selection to slot 0 and disables both dictionaries.
       Restoring the old, now-disabled slot can crash the real LE. */
    base_reset();publish();fixture.ui.electronic_selected=1;
    logical_enabled[0]=logical_enabled[1]=0;
    assert(dictionary_reply(&fixture,1)==0);
    assert(select_calls==0&&ensure_calls==1);
    expect_empty_reply();
    /* A valid body must not be discarded by an attempt to restore a slot
       that was enabled for the previous candidate, but is disabled now. */
    base_reset();publish();
    logical_enabled[0]=0;
    assert(dictionary_reply(&fixture,1)==0);
    assert(select_calls==1&&ensure_calls==1);
    expect_only_second();
    /* A click traverses without prepare/collection resetting the headword.
       Stable public ids follow path identity through metadata reordering. */
    base_reset();assert(dictionary_reply(&fixture,1)==0);
    UTFCHAR target_units[]={0x7d00,0x3000};atok_text target={target_units,2};
    search_word=&target;reply_size=0;
    int previous_calls=calls,previous_ensure=ensure_calls;
    assert(dictionary_search_reply(&fixture,1,"electronic:0",&target)==0);
    assert(search_calls==1&&reply_type==109&&calls==previous_calls&&ensure_calls==previous_ensure);
    assert(wire_u32(reply_data)==1&&wire_u32(reply_data+4)==1);
    size_t search_offset=8;
    assert(wire_u32(reply_data+search_offset)==2);search_offset+=4;
    assert(reply_data[search_offset]==0x7d&&reply_data[search_offset+1]==0&&
           reply_data[search_offset+2]==0x30&&reply_data[search_offset+3]==0);search_offset+=4;
    expect_text(&search_offset,"electronic:1");expect_text(&search_offset,"B");expect_text(&search_offset,"bodyB");
    assert(search_offset==reply_size);
    /* Chained traversal accepts the previously resolved dictionary id. */
    assert(dictionary_search_reply(&fixture,1,"electronic:1",&target)==0&&search_calls==2);
    for(int mode=1;mode<=3;++mode) {
        base_reset();assert(dictionary_reply(&fixture,1)==0);search_word=&target;
        search_fault=mode;reply_size=0;
        assert(dictionary_search_reply(&fixture,1,"electronic:0",&target)<0&&reply_size==0);
    }
    for(int mode=5;mode<=8;++mode) {
        base_reset();assert(dictionary_reply(&fixture,1)==0);search_word=&target;
        search_fault=mode;reply_size=0;
        assert(dictionary_search_reply(&fixture,1,"electronic:0",&target)<0&&reply_size==0);
    }
    base_reset();assert(dictionary_reply(&fixture,1)==0);search_word=&target;search_fault=4;reply_size=0;
    assert(dictionary_search_reply(&fixture,1,"electronic:0",&target)==0&&reply_type==109);
    search_offset=16;expect_text(&search_offset,"");expect_text(&search_offset,"");expect_text(&search_offset,"");
    assert(search_offset==reply_size);
    base_reset();assert(dictionary_reply(&fixture,1)==0);search_word=&target;reply_size=0;
    assert(dictionary_search_reply(&fixture,2,"electronic:0",&target)<0&&search_calls==0&&reply_size==0);
    assert(dictionary_search_reply(&fixture,1,"electronic:9",&target)<0&&search_calls==0);
    UTFCHAR invalid_units[]={0xd800,0,':','/','\\','\t',0x7f};
    for(size_t i=0;i<sizeof(invalid_units)/sizeof(invalid_units[0]);++i) {
        atok_text invalid={&invalid_units[i],1};search_word=&invalid;
        assert(dictionary_search_reply(&fixture,1,"electronic:0",&invalid)<0&&search_calls==0);
    }
    base_reset();assert(dictionary_reply(&fixture,1)==0);
    UTFCHAR phrase_units[]={'s','y','n','t','h',' ','p','h','r','a','s','e',' '};
    atok_text phrase={phrase_units,sizeof(phrase_units)/sizeof(phrase_units[0])};
    search_word=&phrase;reply_size=0;
    assert(dictionary_search_reply(&fixture,1,"electronic:0",&phrase)==0&&search_calls==1);
    assert(reply_type==109);search_offset=8;
    expect_text(&search_offset,"synth phrase ");
    /* Capturing disabled metadata for stable provider routing does not publish
       that slot as a clickable source. Never alias a new path onto a known id. */
    base_reset();logical_enabled[0]=0;assert(dictionary_reply(&fixture,1)==0);
    search_word=&target;reply_size=0;
    assert(dictionary_search_reply(&fixture,1,"electronic:0",&target)<0&&search_calls==0);
    assert(dictionary_search_reply(&fixture,1,"electronic:1",&target)==0&&search_calls==1);
    /* Schema 2 carries dictionary-owned definitions, bound to the path used
       for each body. The legacy schema must not trigger resource calls. */
    base_reset();rich_markup=1;
    uint64_t before=detail_state_hash(&fixture.ui);
    assert(dictionary_reply_version(&fixture,1,2)==0&&raw_calls>0);
    assert(wire_u32(reply_data)==2&&detail_state_hash(&fixture.ui)==before);
    offset=8;expect_text(&offset,"w");assert(wire_u32(reply_data+offset)==2);offset+=4;
    for(int entry=0;entry<2;++entry){
        expect_text(&offset,entry?"electronic:1":"electronic:0");
        expect_text(&offset,entry?"B":"A");expect_text(&offset,"<EXT0A>synthetic rich text</EXT0A>");
        uint32_t count=wire_u32(reply_data+offset);offset+=4;assert(count==2);
        int style_seen=0,base_seen=0;
        for(uint32_t i=0;i<count;++i){
            uint32_t type=wire_u32(reply_data+offset),key=wire_u32(reply_data+offset+4);
            assert(wire_u32(reply_data+offset+8)==0);offset+=12;
            if(type==1){assert(key==10);expect_text(&offset,"<EXT0A color=blue />");++style_seen;}
            else{assert(type==4&&key==0);expect_text(&offset,"");++base_seen;}
            assert(wire_u32(reply_data+offset)==0);offset+=4; /* Binary byte length. */
        }
        assert(style_seen==1&&base_seen==1);
    }
    assert(offset==reply_size);
    assert(host_readonly_begin(0xdeadbeefu)==0&&host_readonly_end()==0);
    for(int mode=1;mode<=4;++mode){
        base_reset();rich_markup=1;raw_fault=mode;
        assert(dictionary_reply_version(&fixture,1,2)<0&&reply_size==0);
        assert(leaked_commits==0);
        assert(host_readonly_begin(0xdeadbeefu)==0&&host_readonly_end()==0);
    }
    /* A well-formed image over the decode budget must not erase valid text. */
    base_reset();rich_markup=2;before=detail_state_hash(&fixture.ui);
    assert(dictionary_reply_version(&fixture,1,2)==0&&raw_calls>0&&reply_size>0);
    assert(detail_state_hash(&fixture.ui)==before);
    /* A binary limit must not discard unrelated formatting definitions.
       Keep the decoder cap above: no retry with an expanded allocation limit. */
    offset=8;expect_text(&offset,"w");assert(wire_u32(reply_data+offset)==2);offset+=4;
    for(int entry=0;entry<2;++entry){
        expect_text(&offset,entry?"electronic:1":"electronic:0");
        expect_text(&offset,entry?"B":"A");
        expect_text(&offset,"<EXT0A>synthetic rich text</EXT0A><IMG source=99 subst=\"fallback\" />");
        uint32_t resources=wire_u32(reply_data+offset);offset+=4;
        assert(resources==2);
        int style_seen=0,base_seen=0;
        for(uint32_t i=0;i<resources;++i){
            uint32_t type=wire_u32(reply_data+offset),key=wire_u32(reply_data+offset+4);
            assert(wire_u32(reply_data+offset+8)==0);offset+=12;
            if(type==1){assert(key==10);expect_text(&offset,"<EXT0A color=blue />");++style_seen;}
            else{assert(type==4&&key==0);expect_text(&offset,"");++base_seen;}
            assert(wire_u32(reply_data+offset)==0);offset+=4;
        }
        assert(style_seen==1&&base_seen==1);
    }
    assert(offset==reply_size);
    assert(host_readonly_begin(0xdeadbeefu)==0&&host_readonly_end()==0);
    /* Keep a small image from the same body when a different image exceeds
       the per-decode cap. The larger resource is omitted, not retried larger. */
    base_reset();rich_markup=3;before=detail_state_hash(&fixture.ui);
    int retained_rc=dictionary_reply_version(&fixture,1,2);
    assert(retained_rc==0&&raw_calls>=3&&reply_size>0);
    assert(detail_state_hash(&fixture.ui)==before);
    offset=8;expect_text(&offset,"w");assert(wire_u32(reply_data+offset)==2);offset+=4;
    for(int entry=0;entry<2;++entry){
        expect_text(&offset,entry?"electronic:1":"electronic:0");
        expect_text(&offset,entry?"B":"A");
        expect_text(&offset,"<EXT0A>synthetic rich text</EXT0A><IMG source=98 /><IMG source=99 />");
        expect_retained_resources(&offset,0,1);
    }
    assert(offset==reply_size&&host_readonly_begin(0xdeadbeefu)==0&&host_readonly_end()==0);
    /* Each individual image decodes within 128 KiB, but the aggregate exceeds
       the existing 96 KiB budget. Retain formatting and the first fitting image. */
    base_reset();rich_markup=4;before=detail_state_hash(&fixture.ui);
    assert(dictionary_reply_version(&fixture,1,2)==0&&raw_calls>=2&&reply_size>0);
    assert(detail_state_hash(&fixture.ui)==before);
    offset=8;expect_text(&offset,"w");assert(wire_u32(reply_data+offset)==2);offset+=4;
    for(int entry=0;entry<2;++entry){
        expect_text(&offset,entry?"electronic:1":"electronic:0");
        expect_text(&offset,entry?"B":"A");
        expect_text(&offset,"<EXT0A>synthetic rich text</EXT0A><IMG source=97 /><IMG source=98 />");
        if(entry==0)expect_retained_resources(&offset,1,1);
        else expect_retained_resources(&offset,0,1);
    }
    assert(offset==reply_size&&host_readonly_begin(0xdeadbeefu)==0&&host_readonly_end()==0);
    /* After a prior batch decoded successfully, a malformed reply and a
       cleanup-time output in a later batch fail the whole schema-2 query. */
    for(int mode=5;mode<=6;++mode){
        base_reset();rich_markup=3;raw_fault=mode;
        assert(dictionary_reply_version(&fixture,1,2)<0&&raw_calls>=3&&reply_size==0);
        assert(leaked_commits==0&&host_readonly_begin(0xdeadbeefu)==0&&host_readonly_end()==0);
    }
    /* Rich navigation must carry the resolved provider's own resources too,
       not just change the schema number on a legacy response. */
    base_reset();rich_markup=1;assert(dictionary_reply_version(&fixture,1,2)==0);
    search_word=&target;reply_size=0;int prior_raw=raw_calls;
    assert(dictionary_search_reply_version(&fixture,1,"electronic:0",&target,2)==0);
    assert(reply_type==109&&wire_u32(reply_data)==2&&raw_calls>prior_raw);
    size_t rich_offset=16;
    expect_text(&rich_offset,"electronic:1");expect_text(&rich_offset,"B");
    expect_text(&rich_offset,"<EXT0A>synthetic rich text</EXT0A>");
    assert(rich_offset+4<reply_size&&wire_u32(reply_data+rich_offset)==2);
    base_reset();assert(dictionary_reply_version(&fixture,1,2)==0);
    search_word=&target;search_fault=4;reply_size=0;
    assert(dictionary_search_reply_version(&fixture,1,"electronic:0",&target,2)==0);
    rich_offset=16;expect_text(&rich_offset,"");expect_text(&rich_offset,"");expect_text(&rich_offset,"");
    assert(rich_offset+4==reply_size&&wire_u32(reply_data+rich_offset)==0);
    /* Page-less consult keeps all enabled dictionaries and their resources,
       even though there is no candidate ordinal or lookup page. */
    base_reset();rich_markup=1;
    fixture.ui.visible=0;
    fixture.ui.total=fixture.ui.ordinal=fixture.ui.page_count=fixture.ui.page_ordinal=0;
    fixture.ui.preedit.data=calloc(1,sizeof(UTFCHAR));assert(fixture.ui.preedit.data);
    fixture.ui.preedit.data[0]='w';fixture.ui.preedit.length=1;
    fixture.ui.preedit_feedback=calloc(1,sizeof(uint32_t));assert(fixture.ui.preedit_feedback);
    fixture.ui.preedit_feedback[0]=1;
    set_notice_capability(7,1);
    dictionary_ops.publish_type22_root=dictionary_publish_type22_root;
    assert(current_span_reply(&fixture)==0 && reply_type==110 && !span_scope);
    size_t span_offset=4,sparse_offset;expect_text(&span_offset,"w");
    assert(wire_u32(reply_data+span_offset)==2);span_offset+=4;
    for(int entry=0;entry<2;++entry) {
        expect_text(&span_offset,entry?"electronic:1":"electronic:0");
        expect_text(&span_offset,entry?"B":"A");
        expect_text(&span_offset,"<EXT0A>synthetic rich text</EXT0A>");
        expect_retained_resources(&span_offset,0,0);
    }
    assert(span_offset==reply_size && select_calls>=1 && leaked_commits==0);
    assert(type22_host_capture_calls==1&&type22_host_publish_calls==1&&
           type22_host_origin==42&&type22_host_selected==0&&
           worker_span_link_leases[0].valid);
    assert(host_readonly_begin(0xdeadbeefu)==0 && host_readonly_end()==0);
    /* A partial host capture cannot authorize the displayed 110 entries. The
     * reply already sent remains successful, but no link lease is retained. */
    worker_span_link_lease_release_session(&fixture,0);
    base_reset();rich_markup=1;fixture.ui.visible=0;
    fixture.ui.total=fixture.ui.ordinal=fixture.ui.page_count=fixture.ui.page_ordinal=0;
    fixture.ui.preedit.data=calloc(1,sizeof(UTFCHAR));assert(fixture.ui.preedit.data);
    fixture.ui.preedit.data[0]='w';fixture.ui.preedit.length=1;
    fixture.ui.preedit_feedback=calloc(1,sizeof(uint32_t));assert(fixture.ui.preedit_feedback);
    fixture.ui.preedit_feedback[0]=1;type22_host_allowed_count_override=1;
    int publishes_before=type22_host_publish_calls;
    int invalidations_before=type22_host_invalidations;
    assert(current_span_reply(&fixture)==0&&reply_type==W_CURRENT_SPAN_REPLY);
    assert(type22_host_publish_calls==publishes_before&&
           type22_host_invalidations>invalidations_before&&
           !worker_span_link_leases[0].valid);
    type22_host_allowed_count_override=0;
    /* A publish failure after 110 is intentionally non-fatal; the old root
     * was invalidated at q22 acceptance and the failed root stays unusable. */
    base_reset();rich_markup=1;fixture.ui.visible=0;
    fixture.ui.total=fixture.ui.ordinal=fixture.ui.page_count=fixture.ui.page_ordinal=0;
    fixture.ui.preedit.data=calloc(1,sizeof(UTFCHAR));assert(fixture.ui.preedit.data);
    fixture.ui.preedit.data[0]='w';fixture.ui.preedit.length=1;
    fixture.ui.preedit_feedback=calloc(1,sizeof(uint32_t));assert(fixture.ui.preedit_feedback);
    fixture.ui.preedit_feedback[0]=1;type22_host_publish_fail=1;
    invalidations_before=type22_host_invalidations;
    assert(current_span_reply(&fixture)==0&&reply_type==W_CURRENT_SPAN_REPLY);
    assert(type22_host_publish_calls==publishes_before+1&&
           type22_host_invalidations>invalidations_before&&
           !worker_span_link_leases[0].valid);
    type22_host_publish_fail=0;
    worker_span_link_lease_release_session(&fixture,0);
    base_reset();rich_markup=1;fixture.ui.visible=0;
    fixture.ui.total=fixture.ui.ordinal=fixture.ui.page_count=fixture.ui.page_ordinal=0;
    fixture.ui.preedit.data=calloc(1,sizeof(UTFCHAR));assert(fixture.ui.preedit.data);
    fixture.ui.preedit.data[0]='w';fixture.ui.preedit.length=1;
    fixture.ui.preedit_feedback=calloc(1,sizeof(uint32_t));assert(fixture.ui.preedit_feedback);
    fixture.ui.preedit_feedback[0]=1;set_notice_capability(7,0);
    int captures_before=type22_host_capture_calls;
    assert(current_span_reply(&fixture)==0&&reply_type==W_CURRENT_SPAN_REPLY);
    assert(type22_host_capture_calls==captures_before&&
           !worker_span_link_leases[0].valid);
    /* Compact 110 source slot zero binds the remaining enabled provider's
     * path, even when the selected provider is not metadata slot zero. */
    base_reset();rich_markup=1;fixture.ui.visible=0;selected=1;
    logical_enabled[0]=0;logical_enabled[1]=1;
    fixture.ui.total=fixture.ui.ordinal=fixture.ui.page_count=fixture.ui.page_ordinal=0;
    fixture.ui.preedit.data=calloc(1,sizeof(UTFCHAR));assert(fixture.ui.preedit.data);
    fixture.ui.preedit.data[0]='w';fixture.ui.preedit.length=1;
    fixture.ui.preedit_feedback=calloc(1,sizeof(uint32_t));assert(fixture.ui.preedit_feedback);
    fixture.ui.preedit_feedback[0]=1;set_notice_capability(7,1);
    type22_host_expected_count=1;type22_expect_sparse=1;
    assert(current_span_reply(&fixture)==0&&reply_type==W_CURRENT_SPAN_REPLY);
    sparse_offset=4;expect_text(&sparse_offset,"w");
    assert(wire_u32(reply_data+sparse_offset)==1);sparse_offset+=4;
    expect_text(&sparse_offset,"electronic:0");
    expect_text(&sparse_offset,"B");expect_text(&sparse_offset,"<EXT0A>synthetic rich text</EXT0A>");
    expect_retained_resources(&sparse_offset,0,0);
    assert(sparse_offset==reply_size&&type22_host_selected==0&&
           type22_host_publish_calls==publishes_before+2);
    type22_host_expected_count=2;type22_expect_sparse=0;
    worker_span_link_lease_release_session(&fixture,0);
    atok_text only_path=fixture.ui.electronic_paths[fixture.ui.electronic_selected];
    uint32_t gap_id=1;
    int publish_count_before=type22_host_publish_calls;
    invalidations_before=type22_host_invalidations;
    assert(dictionary_publish_type22_root(&fixture,&only_path,&gap_id,1,0)<0);
    assert(type22_host_publish_calls==publish_count_before&&
           type22_host_invalidations>invalidations_before&&
           !worker_span_link_leases[0].valid);
    /* Selection/output failures still suppress 110. A restored-body mismatch
     * only suppresses link-root publication; the legacy 110 display survives. */
    for(int mode=1;mode<=3;++mode) {
        base_reset();rich_markup=1;fixture.ui.visible=0;
        fixture.ui.total=fixture.ui.ordinal=fixture.ui.page_count=fixture.ui.page_ordinal=0;
        fixture.ui.preedit.data=calloc(1,sizeof(UTFCHAR));assert(fixture.ui.preedit.data);
        fixture.ui.preedit.data[0]='w';fixture.ui.preedit.length=1;
        fixture.ui.preedit_feedback=calloc(1,sizeof(uint32_t));assert(fixture.ui.preedit_feedback);
        fixture.ui.preedit_feedback[0]=1;span_fault=mode;reply_size=0;reply_type=0;
        int captures_before=type22_host_capture_calls;
        int rc=current_span_reply(&fixture);
        if(mode<3) {
            assert(rc<0&&reply_size==0&&reply_type!=110);
        } else {
            assert(rc==0&&reply_size>0&&reply_type==110&&
                   type22_host_capture_calls==captures_before);
        }
        assert(!span_scope&&leaked_commits==0);
        assert(fixture.ui.electronic_selected==0&&selected==0);
        assert(host_readonly_begin(0xdeadbeefu)==0&&host_readonly_end()==0);
        span_fault=0;atok_adapter_destroy(&fixture.ui);
    }
    base_reset();rich_markup=5;audio_chunks_received=0;
    assert(dictionary_reply_version(&fixture,1,2)==0);
    assert(audio_chunks_received==2&&reply_type==108&&leaked_commits==0);
    base_reset();rich_markup=5;audio_large=1;audio_chunks_received=0;
    assert(dictionary_reply_version(&fixture,1,2)==0);
    assert(audio_chunks_received==128&&audio_offsets[0]==4194304&&audio_offsets[1]==4194304);
    assert(reply_type==108&&leaked_commits==0);
    base_reset();rich_markup=5;audio_oversize=1;audio_chunks_received=0;
    const uint64_t audio_before=detail_state_hash(&fixture.ui);
    (void)dictionary_reply_version(&fixture,1,2);
    assert(audio_chunks_received==0&&detail_state_hash(&fixture.ui)==audio_before&&leaked_commits==0);
    atok_adapter_destroy(&fixture.ui);
    return 0;
}
