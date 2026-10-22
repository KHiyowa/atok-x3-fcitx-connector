/* Exercise the production collector against synthetic, reordering LE callbacks. */
#define _GNU_SOURCE
#define atok_electronic_title_read fixture_electronic_title_read
#define main electronic_collection_worker_main
#include "../../src/worker/main.c"
#undef main
#undef atok_electronic_title_read
#include <assert.h>

static host_session fixture;
static unsigned char reply_data[2048];
static uint32_t reply_size;
static uint32_t reply_type;
static const atok_text *search_word;
static int search_calls,search_fault;
static int fault, selected, calls;
static int ensure_calls, select_calls, empty_select_paths, last_select_index;
static int logical_empty_name[2], logical_empty_path[2], logical_enabled[2];
static int recover_titles,recovery_reads;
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
    (void)fd;assert((type==108||type==109)&&req==42&&sid==7&&n<=sizeof(reply_data));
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
    IMText heading=search_word?txt(search_word->data,search_word->length):txt(word,1);
    IMText bodies[]={heading,txt(empty,0),txt(empty,0),txt(body,search_fault==4?0:5)};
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
    assert(sid==7&&ordinal==1&&seq&&path&&path->encoding==UTF16_CODESET);
    if(!path->char_length)++empty_select_paths;
    assert(path->char_length==1&&path->text.utf_chars);
    UTFCHAR c=path->text.utf_chars[0];
    assert(c=='a'||c=='b');
    assert(index>=0&&index<fixture.ui.electronic_count);
    assert(fixture.ui.electronic_paths[index].length==path->char_length);
    assert(!memcmp(fixture.ui.electronic_paths[index].data,path->text.utf_chars,
                   path->char_length*sizeof(UTFCHAR)));
    ++calls;++select_calls;last_select_index=index;selected=c=='b';publish();return 0;
}
int host_basic_dictionary_availability(uint32_t sid,uint32_t ordinal,uint32_t seq,IMAuxDrawCallbackStruct **reply) {
    (void)sid;(void)ordinal;(void)seq;(void)reply;return -1;
}
int host_ensure_detail(uint32_t sid,uint32_t ordinal) {
    assert(sid==7&&ordinal==1);++ensure_calls;return 0;
}
static void expect_text(size_t *offset,const char *s) {
    size_t n=strlen(s);assert(wire_u32(reply_data+*offset)==n);*offset+=4;
    for(size_t i=0;i<n;i++){assert(reply_data[*offset]==0&&reply_data[*offset+1]==(unsigned char)s[i]);*offset+=2;}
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
    UTFCHAR invalid_units[]={0xd800,0,':','/','\\',' ',0x7f};
    for(size_t i=0;i<sizeof(invalid_units)/sizeof(invalid_units[0]);++i) {
        atok_text invalid={&invalid_units[i],1};search_word=&invalid;
        assert(dictionary_search_reply(&fixture,1,"electronic:0",&invalid)<0&&search_calls==0);
    }
    /* Capturing disabled metadata for stable provider routing does not publish
       that slot as a clickable source. Never alias a new path onto a known id. */
    base_reset();logical_enabled[0]=0;assert(dictionary_reply(&fixture,1)==0);
    search_word=&target;reply_size=0;
    assert(dictionary_search_reply(&fixture,1,"electronic:0",&target)<0&&search_calls==0);
    assert(dictionary_search_reply(&fixture,1,"electronic:1",&target)==0&&search_calls==1);
    atok_adapter_destroy(&fixture.ui);
    return 0;
}
