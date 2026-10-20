#define _GNU_SOURCE
#define main detail_dispatch_entry
#include "../../src/worker/main.c"
#undef main
#include <assert.h>

static host_session session;
static uint32_t types[16], requests[16], sessions[16], codes[16];
static unsigned count;
host_session *host_find(uint32_t id) { return id==7 ? &session : NULL; }
host_session *host_slot(int index) { return index==0 ? &session : NULL; }
int host_open(const char *m,atok_output_fn o) { (void)m;(void)o;return 0; }
int host_create(uint32_t id) { (void)id;return -1; }
int host_destroy(uint32_t id) { (void)id;return -1; }
int host_focus(uint32_t id,int f) { (void)id;(void)f;return -1; }
int host_key(uint32_t id,int c,int ch,int m) { (void)id;(void)c;(void)ch;(void)m;return -1; }
int host_lookup(uint32_t id,int a,int o) { (void)id;(void)a;(void)o;return -1; }
int host_aux_get(uint32_t id,int i,int ni,const int *v,int ns,IMText *t,IMAuxDrawCallbackStruct **r)
{ (void)id;(void)i;(void)ni;(void)v;(void)ns;(void)t;(void)r;return -1; }
void host_aux_get_done(uint32_t id) { (void)id; }
int host_aux_set(uint32_t id,int i,int ni,const int *v,int ns,IMText *t)
{ (void)id;(void)i;(void)ni;(void)v;(void)ns;(void)t;return -1; }
void host_close(void) {}
uint32_t wire_u32(const unsigned char *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t v) { p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd; assert(count<16); types[count]=type;requests[count]=req;sessions[count]=sid;
    codes[count]=data&&n==4?wire_u32(data):0;count++;return 0;
}
static void reset(void) { count=0; }
int main(void)
{
    UTFCHAR word[]={'w'}, note[]={'n'};
    session.id=7; session.ui.focused=session.ui.visible=session.ui.homonym_visible=1;
    session.ui.page_count=session.ui.page_ordinal=1; session.ui.total=session.ui.ordinal=1;
    session.ui.candidates[0]=(atok_text){word,1};session.ui.homonym_count=1;
    session.ui.homonym_words[0]=(atok_text){word,1};session.ui.homonym_notes[0]=(atok_text){note,1};
    peer=1;request_id=51;gui_role[0]=ROLE_NORMAL;
    unsigned char schema[4]={0,0,0,1};
    wire_message m={W_GET_DETAIL,51,7,4,schema};
    assert(dispatch(&m)==0);
    assert(types[0]==W_DETAIL_REPLY&&requests[0]==51&&sessions[0]==7);
    for(unsigned i=0;i<count;i++) assert(types[i]!=W_COMMIT&&types[i]!=W_FORWARD);
    reset();m.length=0;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST);
    reset();m.length=4;schema[3]=2;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_REQUEST);
    reset();schema[3]=1;gui_role[0]=ROLE_PROPERTYAUX;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    reset();gui_role[0]=ROLE_DICUT;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    reset();gui_role[0]=ROLE_NATIVE_PROPERTYAUX;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    reset();gui_role[0]=ROLE_NATIVE_DICUT;assert(dispatch(&m)==0);
    assert(types[0]==W_ERROR&&codes[0]==E_STATE);
    puts("PASS detail dispatch role, schema, correlation and no-input-effects");
    return 0;
}
