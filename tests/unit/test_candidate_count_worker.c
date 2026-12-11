/* Synthetic profile and synthetic LE replies only; no product assets.
 * Focus: the stored "[入力・変換] 次候補表示までの変換回数" is overlaid only
 * for the exact GUI role, exact shape/token/order, and exact key. Boundary 0
 * and 65535 are valid, missing/foreign/invalid values keep or fail closed, and
 * the key coexists with the prediction-frequency and bitmask overlays. */
#define _GNU_SOURCE
#define main candidate_count_worker_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

#define MAX_KEYS 64
#define CANDIDATE_KEY "次候補表示までの変換回数"

static host_session fixture_session;
static IMAuxDrawCallbackStruct fixture_reply;
static int fixture_ints[7];
static IMText fixture_texts[2*MAX_KEYS];
static uint16_t *le_units[2*MAX_KEYS];
static unsigned le_unit_count;
static unsigned char *captured;
static uint32_t captured_length;
static int reply_fault;
static const char *le_candidate_value;

host_session *host_slot(int slot) { return slot==0 ? &fixture_session : NULL; }
/* Unused by this fixture; defined so sanitizer builds keep the link closed. */
int host_ensure_detail(uint32_t sid,uint32_t ordinal) { (void)sid;(void)ordinal;return -1; }

static const char *le_value(const char *key)
{
    if(!strcmp(key,CANDIDATE_KEY))return le_candidate_value?le_candidate_value:"65535";
    if(!strcmp(key,"推測変換候補の表示頻度"))return "0";
    if(!strcmp(key,"句読点モード"))return "1111";
    return "untouched";
}
int host_aux_get(uint32_t sid,int index,int ni,const int *ints,int ns,IMText *texts,
                 IMAuxDrawCallbackStruct **out)
{
    assert(sid==2 && index==4 && ni==5 && ns>=2 && ns<=MAX_KEYS);
    fixture_ints[0]=7; fixture_ints[1]=2*ns-1; fixture_ints[2]=0x04300003;
    fixture_ints[3]=ints[3]; fixture_ints[4]=1; fixture_ints[5]=0; fixture_ints[6]=ns-1;
    fixture_texts[0]=texts[0];
    le_unit_count=0;
    for(int i=0;i<ns-1;i++) {
        char *key=utf8_from_units(texts[i+1].text.utf_chars,texts[i+1].char_length);
        assert(key);
        const char *value=le_value(key);
        free(key);
        uint32_t n=0;uint16_t *u=utf8_to_units(value,&n);assert(u);
        le_units[le_unit_count++]=u;
        fixture_texts[2*i+1]=texts[i+1];
        fixture_texts[2*i+2]=(IMText){.encoding=UTF16_CODESET,.char_length=n};
        fixture_texts[2*i+2].text.utf_chars=u;
    }
    fixture_reply.count_integer_values=7; fixture_reply.integer_values=fixture_ints;
    fixture_reply.count_string_values=2*ns-1; fixture_reply.string_values=fixture_texts;
    if(reply_fault==1)fixture_ints[3]++;
    else if(reply_fault==2&&ns>2)fixture_texts[1]=texts[2];
    else if(reply_fault==3)fixture_reply.count_string_values--;
    else if(reply_fault==4)fixture_texts[0]=texts[1];
    *out=&fixture_reply; return 0;
}
void host_aux_get_done(uint32_t sid) { assert(sid==2); }
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n) { p[0]=n>>24; p[1]=n>>16; p[2]=n>>8; p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd; (void)req; assert(type==W_AUX_REPLY && sid==2);
    assert(!captured); captured=malloc(n); assert(captured); memcpy(captured,data,n); captured_length=n;
    return 0;
}

static void replace_profile(int directory,const char *content)
{
    int fd=openat(directory,"atokx3.aen",O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);assert(fd>=0);
    size_t n=strlen(content);assert(write(fd,content,n)==(ssize_t)n);close(fd);
}
/* names[0] is the section, names[1..nkeys] are keys. expected NULL means the
 * whole request must fail without a reply; otherwise each entry is the exact
 * value that must be returned (NULL keeps the fixture's LE value). */
static int run_query(const char **names,unsigned nkeys,const char **expected)
{
    unsigned ns=nkeys+1;
    aux_value input[MAX_KEYS];uint16_t *owned[MAX_KEYS];
    assert(ns<=MAX_KEYS);
    for(unsigned i=0;i<ns;i++) {
        uint32_t n=0;owned[i]=utf8_to_units(names[i],&n);assert(owned[i]);
        input[i]=(aux_value){n,owned[i]};
    }
    uint32_t ints[]={5,ns,0x04200003,30,ns-1};unsigned char *data=NULL;size_t n=0;
    assert(aux_wire_encode(4,ints,5,input,ns,&data,&n)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};
    int rc=aux_get(&m,0);
    for(unsigned i=0;i<le_unit_count;i++)free(le_units[i]);
    le_unit_count=0;
    if(expected) {
        assert(rc==0 && captured);
        uint32_t index,ni,outs;aux_value *values=NULL;
        assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&outs)==0);
        assert(index==4 && ni==7 && outs==2*ns-1);
        for(unsigned i=0;i<7;i++)assert(wire_u32(captured+12+4*i)==(uint32_t)fixture_ints[i]);
        char *section=utf8_from_units(values[0].units,values[0].length);
        assert(section && !strcmp(section,names[0]));free(section);
        for(unsigned i=0;i<nkeys;i++) {
            char *key=utf8_from_units(values[2*i+1].units,values[2*i+1].length);
            assert(key && !strcmp(key,names[1+i]));free(key);
            char *value=utf8_from_units(values[2*i+2].units,values[2*i+2].length);assert(value);
            assert(!strcmp(value,expected[i]?expected[i]:le_value(names[1+i])));free(value);
        }
        aux_wire_values_free(values,outs);
    } else assert(rc<0 && !captured);
    free(captured);captured=NULL;free(data);for(unsigned i=0;i<ns;i++)free(owned[i]);
    return rc;
}

static const char *VALID_VALUES[]={"0","1","2","7","99","100","65534","65535"};
static const char *INVALID_VALUES[]={
    "","-1","65536","1x","01","00000","+1"," 7","7 ","0x10","999999999999999999999"
};

static void test_valid_boundaries(int user)
{
    static const char *names[3]={"入力・変換",CANDIDATE_KEY,"connector-unknown"};
    for(unsigned i=0;i<sizeof(VALID_VALUES)/sizeof(VALID_VALUES[0]);i++) {
        char store[128];
        snprintf(store,sizeof(store),"[入力・変換]\n%s=%s\n",CANDIDATE_KEY,VALID_VALUES[i]);
        replace_profile(user,store);
        const char *expected[2]={VALID_VALUES[i],NULL};
        run_query(names,2,expected);
    }
}

static void test_invalid_values_fail_closed(int user)
{
    static const char *names[2]={"入力・変換",CANDIDATE_KEY};
    for(unsigned i=0;i<sizeof(INVALID_VALUES)/sizeof(INVALID_VALUES[0]);i++) {
        char store[160];
        snprintf(store,sizeof(store),"[入力・変換]\n%s=%s\n",CANDIDATE_KEY,INVALID_VALUES[i]);
        replace_profile(user,store);
        run_query(names,1,NULL);
    }
}

static void test_missing_and_foreign_keep_le(int user)
{
    static const char *names[3]={"入力・変換",CANDIDATE_KEY,"connector-unknown"};
    const char *keep[2]={NULL,NULL};
    replace_profile(user,"[入力・変換]\n推測変換候補の表示頻度=2\n");
    run_query(names,2,keep);
    replace_profile(user,"[Other]\n次候補表示までの変換回数=7\n");
    run_query(names,2,keep);
    replace_profile(user,"[入力・変換]\n候補選択キー=英字\n");
    run_query(names,2,keep);
}

static void test_untargeted_get_ignores_invalid_value(int user)
{
    static const char *names[2]={"入力・変換","connector-unknown"};
    const char *keep[1]={NULL};
    replace_profile(user,"[入力・変換]\n次候補表示までの変換回数=not-a-count\n");
    run_query(names,1,keep);
}

static void test_role_isolation(int user)
{
    static const char *names[2]={"入力・変換",CANDIDATE_KEY};
    replace_profile(user,"[入力・変換]\n次候補表示までの変換回数=7\n");
    gui_role[0]=ROLE_NORMAL;
    const char *keep[1]={NULL};
    run_query(names,1,keep);
    gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    const char *stored[1]={"7"};
    run_query(names,1,stored);
}

static void test_coexists_with_other_overlays(int user)
{
    static const char *names[6]={"入力・変換",CANDIDATE_KEY,"推測変換候補の表示頻度",
                                 "句読点モード","connector-unknown-a","connector-unknown-b"};
    replace_profile(user,
        "[入力・変換]\n"
        "次候補表示までの変換回数=0\n"
        "推測変換候補の表示頻度=2\n"
        "句読点モード=0111\n");
    const char *expected[5]={"0","2","0111",NULL,NULL};
    run_query(names,5,expected);
}

static void test_duplicate_and_reply_correlation_fail(int user)
{
    static const char *dup[3]={"入力・変換",CANDIDATE_KEY,CANDIDATE_KEY};
    replace_profile(user,"[入力・変換]\n次候補表示までの変換回数=7\n");
    run_query(dup,2,NULL);
    static const char *names[3]={"入力・変換",CANDIDATE_KEY,"connector-unknown"};
    for(reply_fault=1;reply_fault<=4;++reply_fault)
        run_query(names,2,NULL);
    reply_fault=0;
}

static void test_secure_store(int user)
{
    static const char *names[2]={"入力・変換",CANDIDATE_KEY};
    const char *stored[1]={"7"};
    replace_profile(user,"[入力・変換]\n次候補表示までの変換回数=7\n");
    assert(fchmodat(user,"atokx3.aen",0644,0)==0);
    run_query(names,1,NULL);
    assert(fchmodat(user,"atokx3.aen",0600,0)==0);
    run_query(names,1,stored);
    assert(unlinkat(user,"atokx3.aen",0)==0);
    assert(symlinkat("target",user,"atokx3.aen")==0);
    run_query(names,1,NULL);
    assert(unlinkat(user,"atokx3.aen",0)==0);
    replace_profile(user,"[入力・変換]\n次候補表示までの変換回数=7\n");
    run_query(names,1,stored);
}

int main(void)
{
    char native[]="/tmp/candidate-count-worker-XXXXXX";assert(mkdtemp(native));
    assert(host_native_store(native)==0);
    fixture_session.id=2;gui_role[0]=ROLE_NATIVE_PROPERTYAUX;native_gui_enabled=1;
    peer=1;request_id=1;
    int root=host_native_store_dup();assert(root>=0);assert(mkdirat(root,"users",0700)==0);
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY);assert(users>=0);
    const char *account=host_account_name();assert(account);assert(mkdirat(users,account,0700)==0);
    int user=openat(users,account,O_RDONLY|O_DIRECTORY);assert(user>=0);
    int file=openat(user,"atokx3.aen",O_CREAT|O_EXCL|O_WRONLY,0600);assert(file>=0);
    assert(write(file,"[入力・変換]\n",strlen("[入力・変換]\n"))==(ssize_t)strlen("[入力・変換]\n"));
    close(file);

    test_valid_boundaries(user);
    test_invalid_values_fail_closed(user);
    test_missing_and_foreign_keep_le(user);
    test_untargeted_get_ignores_invalid_value(user);
    test_role_isolation(user);
    test_coexists_with_other_overlays(user);
    test_duplicate_and_reply_correlation_fail(user);
    test_secure_store(user);

    close(user);close(users);close(root);
    puts("PASS candidate-count worker: 0/65535 boundaries, invalid/missing/foreign, role, coexistence, correlation, secure store");
    return 0;
}
