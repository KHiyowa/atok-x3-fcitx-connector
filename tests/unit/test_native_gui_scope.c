/* Boundary checks for the installed native-store PropertyAux settings role
 * (wire type 15 / ROLE_NATIVE_PROPERTYAUX). The role may only read/write the
 * PropertyAux index 4 over the pinned native store; it must never gain normal
 * key input, kana/native Save aliases, or the DicUT role, and the legacy
 * CREATE_GUI/CREATE_DICUT roles stay refused while a native store is pinned. */
#define _GNU_SOURCE
#define main native_gui_scope_entry
#include "../../src/worker/main.c"
#undef main
#include <assert.h>
#include <sys/wait.h>
#include "iml/iml_fop.h"

static host_session native_session;
static host_session other_session;
static host_session third_session;
static IMAuxDrawCallbackStruct reply;
static uint32_t reply_ints[8];
static uint32_t sent_types[8];
static uint32_t sent_codes[8];
static unsigned sent_count;
static int aux_int_reply_count;
static unsigned fixture_create_calls, fixture_destroy_calls;
static int fixture_create_ok=1;
static unsigned fixture_focus_calls;
static int fixture_focus_fail;
static int aux_refresh_bad;

host_session *host_find(uint32_t id) { return id==1 ? &native_session : id==2 && other_session.id==2 ? &other_session : id==3 && third_session.id==3 ? &third_session : NULL; }
host_session *host_slot(int index) { return index==0 ? &native_session : index==1 && other_session.id==2 ? &other_session : index==2 && third_session.id==3 ? &third_session : NULL; }
int host_open(const char *module,atok_output_fn output) { (void)module; (void)output; return 0; }
int host_create(uint32_t id) {
    ++fixture_create_calls;
    if (!fixture_create_ok) return -1;
    if (id==2) other_session.id=2;
    if (id==2) other_session.ui.focused=0;
    if (id==3) third_session.id=3;
    if (id==3) third_session.ui.focused=0;
    return 0;
}
int host_destroy(uint32_t id) {
    ++fixture_destroy_calls;
    if (id==2) other_session.ui.focused=0;
    if (id==3) third_session.ui.focused=0;
    return 0;
}
int host_focus(uint32_t id,int focused) {
    if (id!=2 && id!=3) return -1;
    ++fixture_focus_calls;
    if (fixture_focus_fail) return -1;
    if (focused) {
        other_session.ui.focused=0;
        third_session.ui.focused=0;
    }
    if (id==2) other_session.ui.focused=focused;
    else third_session.ui.focused=focused;
    return 0;
}
int host_key(uint32_t id,int code,int character,int modifiers)
{ (void)code; (void)character; (void)modifiers; return id==2 && other_session.ui.focused?0:-1; }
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
int host_basic_dictionary_availability(uint32_t id,uint32_t ordinal,uint32_t sequence,IMAuxDrawCallbackStruct **out)
{ (void)id; (void)ordinal; (void)sequence; (void)out; return -1; }
int host_basic_dictionary_search(uint32_t id,uint32_t ordinal,uint32_t sequence,IMText *word)
{ (void)id; (void)ordinal; (void)sequence; (void)word; return -1; }
int host_aux_get(uint32_t id,int index,int integer_count,const int *integers,
                 int string_count,IMText *strings,IMAuxDrawCallbackStruct **out)
{
    (void)index; (void)integer_count; (void)string_count; (void)strings;
    reply.count_string_values=0; reply.string_values=NULL;
    int count=aux_int_reply_count;
    if (aux_refresh_bad && id==2) count=5;
    if (count) {
        uint32_t command=(uint32_t)integers[2];
        reply_ints[0]=(uint32_t)count; reply_ints[1]=0;
        reply_ints[2]=command+0x00100000u; reply_ints[3]=(uint32_t)integers[3];
        reply_ints[4]=1; reply_ints[5]=0;
        reply.count_integer_values=count; reply.integer_values=(int *)reply_ints;
    } else {
        reply.count_integer_values=0; reply.integer_values=NULL;
    }
    *out=&reply; return 0;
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
void host_aux_get_done(uint32_t id) { (void)id; }
int host_aux_set(uint32_t id,int index,int integer_count,const int *integers,
                 int string_count,IMText *strings)
{ (void)id; (void)index; (void)integer_count; (void)integers; (void)string_count; (void)strings; return -1; }
void host_close(void) {}
uint32_t wire_u32(const unsigned char *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n) { p[0]=n>>24; p[1]=n>>16; p[2]=n>>8; p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t request,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd; (void)request; (void)sid;
    assert(sent_count<sizeof(sent_types)/sizeof(sent_types[0]));
    sent_types[sent_count]=type;
    sent_codes[sent_count]=data && n==4 ? wire_u32(data) : 0;
    ++sent_count; return 0;
}

static size_t aux_payload(unsigned char *out,uint32_t index,const uint32_t *ints,uint32_t ni,
                          const uint16_t *text,uint32_t units)
{
    wire_put(out,index); wire_put(out+4,ni); wire_put(out+8,text ? 1u : 0u);
    size_t n=12;
    for (uint32_t i=0;i<ni;++i,n+=4) wire_put(out+n,ints[i]);
    if (text) { wire_put(out+n,units); n+=4; for (uint32_t i=0;i<units;++i,n+=2){ out[n]=text[i]>>8; out[n+1]=text[i]; } }
    return n;
}

static void expect_refused(wire_message *m)
{
    sent_count=0;
    assert(dispatch(m)==0);
    assert(sent_count==2 && sent_types[0]==W_ERROR && sent_types[1]==W_DONE);
    assert(sent_codes[0]==E_STATE && sent_codes[1]==E_STATE);
}
static void write_profile_at(int user,const char *value)
{
    int fd=openat(user,"atokx3.aen",O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);
    assert(fd>=0);
    char data[1024];
    int n=snprintf(data,sizeof(data),"[省入力データ]\nシステムデータ１=ON,1,%s,\n",value);
    assert(n>0&&(size_t)n<sizeof(data));
    assert(write(fd,data,(size_t)n)==n);assert(close(fd)==0);
}
static void write_raw_profile_at(int user,const char *data,size_t size)
{
    int fd=openat(user,"atokx3.aen",O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);
    assert(fd>=0);assert(write(fd,data,size)==(ssize_t)size);assert(close(fd)==0);
}

int main(void)
{
    native_session.id=1;
    gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    char native[PATH_MAX];
    const char *test_parent=getenv("ATOK_TEST_STORE_PARENT");
    if(!test_parent)test_parent="/tmp";
    int native_n=snprintf(native,sizeof(native),"%s/atok-native-gui-XXXXXX",test_parent);
    assert(native_n>0&&(size_t)native_n<sizeof(native));
    assert(mkdtemp(native));
    assert(host_native_store(native)==0);
    if(getenv("ATOK_TEST_STORE_PARENT")) {
        int checkfd=host_native_store_dup();assert(checkfd>=0);
        struct statfs fs;assert(!fstatfs(checkfd,&fs));
        assert((unsigned long)fs.f_type!=(unsigned long)TMPFS_MAGIC);
        close(checkfd);
    }
    native_gui_enabled=1;
    allow_native_save=0; allow_dicut_initial_view=1; fresh_store_attested=1;
    host_file_function("_fop_basicfopset");
    peer=1; request_id=1; ipc_diag=0;

    /* Create-time guard is role-independent and affirmative-only. It must
     * inspect an ordinary native store without fresh-store/tmpfs attestation. */
    int store=host_native_store_dup();assert(store>=0);
    assert(!mkdirat(store,"users",0700));
    int users=openat(store,"users",O_RDONLY|O_DIRECTORY|O_NOFOLLOW);assert(users>=0);
    const char *account=host_account_name();assert(account);
    assert(!mkdirat(users,account,0700));
    int user=openat(users,account,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);assert(user>=0);
    char unsafe_base[234];memset(unsafe_base,'x',232);unsafe_base[232]=0;
    write_profile_at(user,unsafe_base);
    unsigned calls_before=fixture_create_calls;
    wire_message guarded_create={W_CREATE_NATIVE_GUI,8,44,0,NULL};
    expect_refused(&guarded_create);
    assert(fixture_create_calls==calls_before);
    guarded_create.type=W_CREATE;
    expect_refused(&guarded_create);
    assert(fixture_create_calls==calls_before);
    native_dicut_enabled=1;
    guarded_create.type=W_CREATE_NATIVE_DICUT;
    expect_refused(&guarded_create);
    assert(fixture_create_calls==calls_before);
    char safe_base[233];memset(safe_base,'x',231);safe_base[231]=0;
    write_profile_at(user,safe_base);
    guarded_create.type=W_CREATE_NATIVE_GUI;
    sent_count=0;assert(dispatch(&guarded_create)==0);
    assert(fixture_create_calls==calls_before+1&&sent_types[sent_count-1]==W_DONE&&sent_codes[sent_count-1]==0);
    guarded_create.type=W_CREATE;
    sent_count=0;assert(dispatch(&guarded_create)==0);
    assert(fixture_create_calls==calls_before+2&&sent_types[sent_count-1]==W_DONE&&sent_codes[sent_count-1]==0);
    guarded_create.type=W_CREATE_NATIVE_DICUT;
    sent_count=0;assert(dispatch(&guarded_create)==0);
    assert(fixture_create_calls==calls_before+3&&sent_types[sent_count-1]==W_DONE&&sent_codes[sent_count-1]==0);
    const char unparseable_safe[]="[Other]\nvalue=\xff\n[省入力データ]\nシステムデータ１=ON,1,safe.dar,\n";
    write_raw_profile_at(user,unparseable_safe,sizeof(unparseable_safe)-1);
    guarded_create.type=W_CREATE_NATIVE_GUI;
    sent_count=0;assert(dispatch(&guarded_create)==0);
    assert(fixture_create_calls==calls_before+4&&sent_types[sent_count-1]==W_DONE&&sent_codes[sent_count-1]==0);
    assert(!fchmodat(user,"atokx3.aen",0644,0));
    sent_count=0;assert(dispatch(&guarded_create)==0);
    assert(fixture_create_calls==calls_before+5&&sent_types[sent_count-1]==W_DONE&&sent_codes[sent_count-1]==0);
    assert(!fchmodat(user,"atokx3.aen",0600,0));
    native_dicut_enabled=0;
    assert(!unlinkat(user,"atokx3.aen",0));
    assert(!unlinkat(users,account,AT_REMOVEDIR));
    assert(!unlinkat(store,"users",AT_REMOVEDIR));
    close(user);close(users);close(store);

    /* The new installed-native dictionary type must be named in diagnostics,
     * not reported as an unknown wire type. */
    assert(!strcmp(type_name(W_CREATE_NATIVE_DICUT),"CREATE_NATIVE_DICUT"));

    /* Normal input, kana Save, and DicUT operations are refused for this role. */
    unsigned char key[12]={0,0,0,65,0,0,0,97,0,0,0,0};
    wire_message k={W_KEY,1,1,12,key};
    expect_refused(&k);
    unsigned char slop[12]={0,0,0,4,0,0,0,0,0,0,0,0};
    wire_message f={W_FOCUS,1,1,4,slop};
    expect_refused(&f);
    wire_message ka={W_AUX_SAVE,1,1,12,slop};
    expect_refused(&ka);
    wire_message dl={W_DICUT_INITIAL,1,1,12,slop};
    expect_refused(&dl);
    wire_message ds={W_DICUT_SET,1,1,12,slop};
    expect_refused(&ds);

    /* Legacy GUI roles stay refused while a native store is pinned. */
    wire_message cg={W_CREATE_GUI,1,2,0,NULL};
    expect_refused(&cg);
    wire_message cd={W_CREATE_DICUT,1,2,0,NULL};
    expect_refused(&cd);

    /* The native role needs the explicit launcher capability. */
    sent_count=0; native_gui_enabled=0;
    wire_message cn={W_CREATE_NATIVE_GUI,1,2,0,NULL};
    expect_refused(&cn);
    native_gui_enabled=1;

    /* Native Save stays behind the separate Save opt-in. */
    unsigned char save[28]; uint32_t save_ints[]={4,0,0x0420000au,0};
    size_t save_len=aux_payload(save,4,save_ints,4,NULL,0);
    wire_message ns={W_NATIVE_SAVE,1,1,(uint32_t)save_len,save};
    expect_refused(&ns);

    /* With the Save opt-in, a property Save then Style/Main Finish reaches the
     * real LE reply shape and completes. */
    allow_native_save=1; aux_int_reply_count=6;
    uint32_t prop_ints[]={5,1,0x04200004u,30,0}; uint16_t pval[]={'v'};
    unsigned char prop[64]; size_t prop_len=aux_payload(prop,4,prop_ints,5,pval,1);
    wire_message np={W_NATIVE_SAVE,1,1,(uint32_t)prop_len,prop};
    sent_count=0; assert(dispatch(&np)==0);
    assert(sent_count==3 && sent_types[0]==W_AUX_REPLY && sent_types[1]==W_SNAPSHOT &&
           sent_types[2]==W_DONE && sent_codes[2]==0);
    sent_count=0; assert(dispatch(&ns)==0); /* Main Finish 0x0420000a */
    assert(sent_count==3 && sent_types[0]==W_AUX_REPLY && sent_types[1]==W_SNAPSHOT &&
           sent_types[2]==W_DONE && sent_codes[2]==0);

    /* A failed live settings reload rebuilds this idle ordinary session. */
    other_session=(host_session){0}; other_session.id=2; other_session.ui.focused=1;
    fixture_create_calls=fixture_destroy_calls=0;
    fixture_focus_calls=0;
    aux_int_reply_count=6;
    sent_count=0; assert(dispatch(&np)==0); /* property Save arms the transaction */
    assert(native_save_pending && native_save_owner==1 && native_property_pending);
    aux_refresh_bad=1; /* the ordinary session's live reload reply is malformed */
    sent_count=0; assert(dispatch(&ns)==0); /* Main Finish 0x0420000a */
    aux_refresh_bad=0;
    assert(!refresh_poison_overflow && !refresh_poisoned(2));
    assert(fixture_destroy_calls==1 && fixture_create_calls==1);
    assert(fixture_focus_calls==1 && other_session.ui.focused);
    assert(!native_save_pending && !native_property_pending);
    /* The dispatch tail snapshots every live session, so the ordinary
     * session's snapshot appears alongside the owner's reply. */
    assert(sent_count==4 && sent_types[0]==W_AUX_REPLY && sent_types[1]==W_SNAPSHOT &&
           sent_types[2]==W_SNAPSHOT && sent_types[3]==W_DONE && sent_codes[3]==0);
    /* The rebuilt ordinary session keeps taking input. */
    unsigned char ordinary_key[12]={0,0,0,65,0,0,0,97,0,0,0,0};
    wire_message ok={W_KEY,3,2,12,ordinary_key};
    sent_count=0; assert(dispatch(&ok)==0);
    assert(!(sent_types[0]==W_ERROR && sent_codes[0]==E_STATE));
    /* Creating an unrelated fresh session must not unprotect a session
     * whose settings rebuild failed to restore focus. */
    fixture_focus_fail=1;
    sent_count=0; assert(dispatch(&np)==0);
    aux_refresh_bad=1;
    sent_count=0; assert(dispatch(&ns)==0);
    aux_refresh_bad=0; fixture_focus_fail=0;
    wire_message create_other={W_CREATE,4,3,0,NULL};
    sent_count=0; assert(dispatch(&create_other)==0);
    /* A later focus event is not proof that settings were reloaded safely. */
    other_session.ui.focused=1;
    sent_count=0; assert(dispatch(&ok)==0);
    assert(sent_types[0]==W_ERROR && sent_codes[0]==E_STATE);
    /* A later refresh retry must retain the original focus intent even
     * though the recreated context itself is currently unfocused. */
    other_session.ui.focused=0;
    unsigned focus_calls_before_retry=fixture_focus_calls;
    sent_count=0; assert(dispatch(&np)==0);
    aux_refresh_bad=1;
    sent_count=0; assert(dispatch(&ns)==0);
    aux_refresh_bad=0;
    assert(!refresh_poisoned(2) && other_session.ui.focused &&
           fixture_focus_calls==focus_calls_before_retry+1);
    /* A successful explicit focus-out cancels the stale restoration intent:
     * a later settings rebuild must not steal focus back. */
    fixture_focus_fail=1;
    sent_count=0; assert(dispatch(&np)==0);
    aux_refresh_bad=1;
    sent_count=0; assert(dispatch(&ns)==0);
    aux_refresh_bad=0; fixture_focus_fail=0;
    assert(refresh_focus_pending(2));
    unsigned focus_calls_before_unfocus=fixture_focus_calls;
    unsigned char unfocus_payload[4]={0};
    wire_message unfocus={W_FOCUS,40,2,4,unfocus_payload};
    fixture_focus_fail=1;
    sent_count=0; assert(dispatch(&unfocus)==0);
    assert(sent_count>=2 && sent_types[0]==W_ERROR &&
           sent_codes[0]==E_ENGINE && sent_types[sent_count-1]==W_DONE &&
           sent_codes[sent_count-1]==E_ENGINE);
    assert(!other_session.ui.focused && refresh_focus_pending(2));
    fixture_focus_fail=0;
    sent_count=0; assert(dispatch(&unfocus)==0);
    assert(!other_session.ui.focused && !refresh_focus_pending(2));
    assert(fixture_focus_calls==focus_calls_before_unfocus+2);
    focus_calls_before_unfocus=fixture_focus_calls;
    assert(sent_count>=2 && sent_types[0]==W_SNAPSHOT &&
           sent_types[sent_count-1]==W_DONE && sent_codes[sent_count-1]==0);
    assert(rebuild_ordinary_sessions(1)==0);
    assert(!other_session.ui.focused && fixture_focus_calls==focus_calls_before_unfocus);
    /* A newer explicit focus on another session supersedes old recovery
     * intent. The real host_focus(1) moves focus away from every other
     * context, so a later rebuild must not restore the former session. */
    unsigned char focus_payload_old[4]={0,0,0,1};
    wire_message focus_old={W_FOCUS,41,2,4,focus_payload_old};
    sent_count=0; assert(dispatch(&focus_old)==0);
    unsigned char focus_payload[4]={0,0,0,1};
    wire_message focus_third={W_FOCUS,42,3,4,focus_payload};
    assert(other_session.ui.focused==1 && third_session.ui.focused==0);
    fixture_focus_fail=1;
    sent_count=0; assert(dispatch(&np)==0);
    aux_refresh_bad=1;
    sent_count=0; assert(dispatch(&ns)==0);
    aux_refresh_bad=0;
    assert(refresh_focus_pending(2));
    sent_count=0; assert(dispatch(&focus_third)==0);
    assert(sent_types[0]==W_ERROR && sent_codes[0]==E_ENGINE);
    assert(refresh_focus_pending(2));
    fixture_focus_fail=0;
    sent_count=0; assert(dispatch(&focus_third)==0);
    assert(sent_types[0]==W_SNAPSHOT && third_session.ui.focused &&
           !other_session.ui.focused && !refresh_focus_pending(2));
    assert(refresh_poisoned(2));
    focus_calls_before_unfocus=fixture_focus_calls;
    assert(rebuild_ordinary_sessions(1)==0);
    assert(!other_session.ui.focused && third_session.ui.focused &&
           fixture_focus_calls==focus_calls_before_unfocus+1);
    /* A successful destroy of the affected id retires only its poison. */
    wire_message destroy_poisoned={W_DESTROY,5,2,0,NULL};
    sent_count=0; assert(dispatch(&destroy_poisoned)==0);
    assert(!refresh_poisoned(2));
    other_session.id=0;
    wire_message recreate_poisoned={W_CREATE,6,2,0,NULL};
    sent_count=0; assert(dispatch(&recreate_poisoned)==0);
    assert(!refresh_poisoned(2) && other_session.id==2);
    third_session.id=0;
    other_session.id=0;

    /* A pending native-save transaction belongs to its session. Destroying a
     * different session must preserve it; destroying its owner must release it. */
    aux_int_reply_count=6;
    sent_count=0; assert(dispatch(&np)==0);
    assert(native_save_pending && native_save_owner==1 && native_property_pending);
    unsigned char destroy_payload[1]={0};
    other_session.id=2;
    wire_message destroy_other={W_DESTROY,2,2,0,destroy_payload};
    sent_count=0; assert(dispatch(&destroy_other)==0);
    assert(native_save_pending && native_save_owner==1 && native_property_pending);
    wire_message destroy_owner={W_DESTROY,1,1,0,destroy_payload};
    sent_count=0; assert(dispatch(&destroy_owner)==0);
    assert(!native_save_pending && !native_property_pending && !native_save_owner);
    assert(sent_count>=2 && sent_types[sent_count-1]==W_DONE);
    other_session.id=0;
    allow_native_save=0; aux_int_reply_count=0;

    /* A read-only PropertyAux Get on index 4 is forwarded and completes. */
    unsigned char get[34]; uint32_t get_ints[]={4,1,0x04200006u,0}; uint16_t style[]={'x'};
    size_t get_len=aux_payload(get,4,get_ints,4,style,1);
    wire_message ag={W_AUX_GET,1,1,(uint32_t)get_len,get};
    sent_count=0; assert(dispatch(&ag)==0);
    assert(sent_count==3 && sent_types[0]==W_AUX_REPLY && sent_types[1]==W_SNAPSHOT &&
           sent_types[2]==W_DONE && sent_codes[2]==0);

    /* A normal role session cannot inherit the native grant. */
    gui_role[0]=ROLE_NORMAL; aux_int_reply_count=0;
    sent_count=0; allow_native_save=1;
    assert(dispatch(&ns)==0);
    assert(sent_count==2 && sent_types[0]==W_ERROR && sent_codes[0]==E_STATE);
    gui_role[0]=ROLE_NATIVE_PROPERTYAUX;

    /* GUI dictionary-set completion reads the pinned native store, not the
     * legacy tmpfs path. */
    const char profile[]="[辞書セット１]\n辞書セット名称=\"fixture-set\"\n";
    int sfd=host_native_store_dup(); assert(sfd>=0);
    assert(mkdirat(sfd,"users",0700)==0);
    int ufd=openat(sfd,"users",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW); assert(ufd>=0);
    const char *user_name=host_account_name(); assert(user_name);
    assert(mkdirat(ufd,user_name,0700)==0);
    int pfd2=openat(ufd,user_name,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW); assert(pfd2>=0);
    int wfd=openat(pfd2,"atokx3.aen",O_WRONLY|O_CREAT|O_EXCL,0600); assert(wfd>=0);
    assert(write(wfd,profile,sizeof(profile)-1)==(ssize_t)(sizeof(profile)-1));
    close(wfd); close(pfd2); close(ufd); close(sfd);
    dicset_profile *native_profile=NULL;
    assert(read_profile(&native_profile,1)==0 && native_profile);
    const char *value=NULL;
    assert(dicset_profile_lookup(native_profile,"辞書セット１","辞書セット名称",&value)==0 &&
           value && !strcmp(value,"fixture-set"));
    dicset_profile_free(native_profile);
    gui_role[0]=ROLE_NATIVE_DICUT;
    native_dicut_enabled=1;
    wire_message wrong_dic_index={W_DICUT_SET,1,1,(uint32_t)save_len,save};
    expect_refused(&wrong_dic_index);
    /* Index 5 carrying a PropertyAux family command is still a wrong shape for
     * the native dictionary route: GET and SET both refuse it as E_STATE. */
    uint32_t prop_family[]={4,0,0x04200003,0};
    unsigned char wrong_family[64];
    size_t wrong_family_len=aux_payload(wrong_family,5,prop_family,4,NULL,0);
    wire_message wrong_family_get={W_DICUT_INITIAL,1,1,(uint32_t)wrong_family_len,wrong_family};
    expect_refused(&wrong_family_get);
    wire_message wrong_family_set={W_DICUT_SET,1,1,(uint32_t)wrong_family_len,wrong_family};
    expect_refused(&wrong_family_set);
    /* A dictionary context can never originate input output, including the
     * installed native variant. Do not leak unexpected tool COMMITs to clients. */
    pid_t child=fork(); assert(child>=0);
    if (!child) {
        gui_role[0]=ROLE_NATIVE_DICUT;
        sent_count=0;
        IMText empty={0};
        output(&native_session,ATOK_COMMIT,&empty);
        _exit(0);
    }
    int status=0;
    assert(waitpid(child,&status,0)==child);
    assert(WIFEXITED(status) && WEXITSTATUS(status)==9);
    /* The same fail-fast guard covers forwarded key output, not only a commit:
     * a dictionary context can never originate client input output. */
    child=fork(); assert(child>=0);
    if (!child) {
        gui_role[0]=ROLE_NATIVE_DICUT;
        sent_count=0;
        IMKeyEventStruct forward={.keyCode=65,.keyChar=97,.modifier=0};
        output(&native_session,ATOK_FORWARD_KEY,&forward);
        _exit(0);
    }
    status=0;
    assert(waitpid(child,&status,0)==child);
    assert(WIFEXITED(status) && WEXITSTATUS(status)==9);
    /* Capacity exhaustion cannot silently forget a poisoned id.  Once the
     * fixed table is full the conservative worker-wide latch fails closed. */
    memset(refresh_poison_ids,0,sizeof(refresh_poison_ids));
    refresh_poison_overflow=0;
    for (uint32_t id=100;id<100+HOST_SESSIONS;++id) refresh_poison_set(id);
    assert(!refresh_poison_overflow);
    refresh_poison_set(100+HOST_SESSIONS);
    assert(refresh_poison_overflow && refresh_poisoned(999));
    refresh_poison_clear(100);
    assert(refresh_poisoned(999));
    int cleanup_root=host_native_store_dup();assert(cleanup_root>=0);
    int cleanup_users=openat(cleanup_root,"users",O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(cleanup_users>=0) {
        int cleanup_user=openat(cleanup_users,host_account_name(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
        if(cleanup_user>=0) {
            (void)unlinkat(cleanup_user,"atokx3.aen",0);
            close(cleanup_user);
            (void)unlinkat(cleanup_users,host_account_name(),AT_REMOVEDIR);
        }
        close(cleanup_users);
        (void)unlinkat(cleanup_root,"users",AT_REMOVEDIR);
    }
    (void)unlinkat(cleanup_root,".connector-lock",0);
    close(cleanup_root);
    assert(!rmdir(native));
    return 0;
}
