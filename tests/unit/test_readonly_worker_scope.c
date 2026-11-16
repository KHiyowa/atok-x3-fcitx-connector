#define _GNU_SOURCE
#define main readonly_worker_entry
#include "../../src/worker/main.c"
#undef main
#include <assert.h>
#include "iml/iml_fop.h"

static host_session session;
static IMAuxDrawCallbackStruct reply;
static iml_fop_basic_fopset_t *fops;
static uint32_t sent_types[8];
static uint32_t sent_codes[8];
static unsigned sent_count;
host_session *host_find(uint32_t id) { return id==1 ? &session : NULL; }
host_session *host_slot(int index) { (void)index; return NULL; }
int host_open(const char *module,atok_output_fn output) { (void)module; (void)output; return 0; }
int host_create(uint32_t id) { (void)id; return -1; }
int host_destroy(uint32_t id) { (void)id; return -1; }
int host_focus(uint32_t id,int focused) { (void)id; (void)focused; return -1; }
int host_key(uint32_t id,int code,int character,int modifiers)
{ (void)id; (void)code; (void)character; (void)modifiers; return -1; }
int host_lookup(uint32_t id,int action,int ordinal)
{ (void)id; (void)action; (void)ordinal; return -1; }
/* The fixture's dispatch is role-gated and never reaches the prediction
 * select, but the worker references the function, so the fixture must
 * provide the symbol. A return of -1 fails the dispatch closed (E_ENGINE). */
int host_prediction_select(uint32_t id,uint32_t selection)
{ (void)id; (void)selection; return -1; }
int host_ensure_detail(uint32_t id,uint32_t ordinal)
{ (void)id; (void)ordinal; return -1; }
int host_basic_dictionary_prepare(uint32_t id,uint32_t ordinal,uint32_t sequence)
{ (void)id; (void)ordinal; (void)sequence; return -1; }
int host_basic_dictionary_select(uint32_t id,uint32_t ordinal,uint32_t sequence,int index,IMText *path)
{ (void)id; (void)ordinal; (void)sequence; (void)index; (void)path; return -1; }
int host_basic_dictionary_availability(uint32_t id,uint32_t ordinal,uint32_t sequence,IMAuxDrawCallbackStruct **reply)
{ (void)id; (void)ordinal; (void)sequence; (void)reply; return -1; }
int host_basic_dictionary_search(uint32_t id,uint32_t ordinal,uint32_t sequence,IMText *word)
{ (void)id; (void)ordinal; (void)sequence; (void)word; return -1; }
int host_aux_get(uint32_t id,int index,int integer_count,const int *integers,
                 int string_count,IMText *strings,IMAuxDrawCallbackStruct **out)
{
    (void)id; (void)index; (void)integer_count; (void)integers;
    (void)string_count; (void)strings; *out=&reply; return 0;
}
void host_current_span_scope(uint32_t id,int active) { (void)id; (void)active; }
void host_current_span_resource_scope(uint32_t id,const IMText *path,int active) { (void)id;(void)path;(void)active; }
int host_correction_capture_begin(host_session *s,host_correction_capture *c)
{ (void)s;(void)c;return -1; }
int host_correction_select(host_session *s,host_correction_capture *c,uint32_t seq,const IMText *path)
{ (void)s;(void)c;(void)seq;(void)path;return -1; }
int host_correction_restore(host_session *s,host_correction_capture *c,uint32_t seq)
{ (void)s;(void)c;(void)seq;return -1; }
int host_correction_republish(host_session *s,host_correction_capture *c,uint32_t ordinal,uint32_t seq)
{ (void)s;(void)c;(void)ordinal;(void)seq;return 0; }
host_correction_result host_correction_verify(const host_session *s,const host_correction_capture *c,int output_seen)
{ (void)s;(void)c;(void)output_seen;return HOST_CORRECTION_ERROR; }
void host_correction_abort(host_session *s,host_correction_capture *c)
{ (void)s;(void)c; }
void host_span_link_invalidate(host_session *s) { (void)s; }
int host_span_link_publish_root(host_session *s,const host_correction_capture *c,
                                const host_span_link_publish_token *token)
{ (void)s;(void)c;(void)token;return -1; }
void host_aux_get_done(uint32_t id)
{
    (void)id;
    assert(fops->fop_write(NULL,-1,"x",1)<0 && errno==EROFS);
}
int host_aux_set(uint32_t id,int index,int integer_count,const int *integers,
                 int string_count,IMText *strings)
{ (void)id; (void)index; (void)integer_count; (void)integers; (void)string_count; (void)strings; return -1; }
void host_close(void) {}
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n)
{ p[0]=n>>24; p[1]=n>>16; p[2]=n>>8; p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t request,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd; (void)request; (void)sid;
    assert(sent_count<sizeof(sent_types)/sizeof(sent_types[0]));
    sent_types[sent_count]=type;
    sent_codes[sent_count]=data && n==4 ? wire_u32(data) : 0;
    ++sent_count; return 0;
}

int main(void)
{
    uint16_t good[]={'a','/','b'}, nul[]={'a',0}, bad_high[]={0xd800}, traversal[]={'a','/','.','.','/','b'};
    assert(readonly_style_units(good,3));
    assert(!readonly_style_units(nul,2) && !readonly_style_units(bad_high,1));
    assert(readonly_style_units(traversal,6));
    assert(!readonly_style_units(good,4097));
    assert(readonly_open_flags(O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW|O_DIRECTORY|O_LARGEFILE));
#ifdef O_PATH
    assert(readonly_open_flags(O_RDONLY|O_PATH));
#endif
#ifdef O_DIRECT
    assert(readonly_open_flags(O_RDONLY|O_DIRECT));
#endif
    assert(!readonly_open_flags(O_WRONLY) && !readonly_open_flags(O_RDWR|O_CLOEXEC));
    assert(!readonly_open_flags(O_RDONLY|O_CREAT) && !readonly_open_flags(O_RDONLY|O_TRUNC));
#ifdef O_TMPFILE
    assert(!readonly_open_flags(O_RDONLY|O_TMPFILE));
#endif
    // Read-only admission still requires a complete GetProperty envelope.
    uint32_t truncated[]={3,0,0x04200003u};
    assert(!aux_command_allowed(truncated,3,0));
    uint32_t property[]={5,2,0x04200003u,0xffffffffu,1};
    assert(aux_command_allowed(property,5,2));
    property[4]=2;assert(!aux_command_allowed(property,5,2));
    uint32_t ints[]={4,1,0x04200005u,7,1};
    uint16_t unit[]={'x'};
    aux_value text[2]={{1,unit},{1,unit}};
    fops=host_file_function("_fop_basicfopset");
    peer=1; request_id=9; ipc_diag=0;
    // Getter families share the same write-denial scope, independent of
    // dictionary name, observed request token, and style-query shape.
    const uint32_t commands[]={0x04200005u,0x04200006u,0x04200003u};
    const uint32_t tokens[]={0,5,0xffffffffu};
    for(size_t c=0;c<sizeof(commands)/sizeof(commands[0]);++c) {
        for(size_t t=0;t<sizeof(tokens)/sizeof(tokens[0]);++t) {
            ints[2]=commands[c];ints[3]=tokens[t];
            uint32_t ni=commands[c]==0x04200003u?5:4;
            uint32_t ns=commands[c]==0x04200003u?2:1;
            ints[0]=ni;ints[1]=ns;
            unsigned char *payload=NULL;size_t length=0;
            assert(aux_wire_encode(4,ints,ni,text,ns,&payload,&length)==0);
            sent_count=0;
            wire_message m={W_AUX_GET,9,1,(uint32_t)length,payload};
            FILE *diagnostic=tmpfile();assert(diagnostic);fflush(stderr);
            int saved_stderr=dup(STDERR_FILENO);assert(saved_stderr>=0);
            assert(dup2(fileno(diagnostic),STDERR_FILENO)>=0);
            assert(dispatch(&m)==0);
            fflush(stderr);assert(dup2(saved_stderr,STDERR_FILENO)>=0);close(saved_stderr);
            rewind(diagnostic);char line[256]={0};
            assert(fread(line,1,sizeof(line)-1,diagnostic)>0);fclose(diagnostic);
            assert(!strcmp(line,"ATOK detail component=aux_failure event=failed reason=readonly_end\n"));
            assert(sent_count==2 && sent_types[0]==W_ERROR && sent_types[1]==W_DONE);
            assert(sent_codes[0]==E_ENGINE && sent_codes[1]==E_ENGINE);
            free(payload);
            // Even a denied mutation during reply cleanup must end the scope.
            assert(host_readonly_begin(0xdeadbeefu)==0);
            assert(host_readonly_end()==0);
        }
    }
    /* A legacy tmpfs attestation cannot authorize a different native store. */
    char native[]="/tmp/atok-native-role-XXXXXX";
    assert(mkdtemp(native));
    assert(host_native_store(native)==0);
    allow_native_save=1; allow_dicut_initial_view=1; fresh_store_attested=1;
    for (unsigned kind=0;kind<2;++kind) {
        sent_count=0;
        wire_message create={kind ? W_CREATE_DICUT : W_CREATE_GUI,10,2,0,NULL};
        assert(dispatch(&create)==0);
        assert(sent_count==2 && sent_types[0]==W_ERROR && sent_types[1]==W_DONE);
        assert(sent_codes[0]==E_STATE && sent_codes[1]==E_STATE);
    }
    /* Installed settings has an explicit, separate native-store capability.
     * Legacy fresh flags above must never authorize this role. */
    wire_message installed={W_CREATE_NATIVE_GUI,11,2,0,NULL};
    sent_count=0; native_gui_enabled=0;
    assert(dispatch(&installed)==0);
    assert(sent_codes[0]==E_STATE && sent_codes[1]==E_STATE);
    sent_count=0; native_gui_enabled=1;
    assert(dispatch(&installed)==0);
    /* Mock host_create returns -1: E_ENGINE proves we passed only this gate. */
    assert(sent_codes[0]==E_ENGINE && sent_codes[1]==E_ENGINE);
    return 0;
}
