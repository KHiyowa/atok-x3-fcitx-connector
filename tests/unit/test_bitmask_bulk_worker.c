/* Synthetic replies and a private synthetic profile, never product assets.
 * Focus: all verified codec-3 bitmask items coexist in one bulk Get, each OFF
 * bit survives, and missing/invalid/duplicate/other-role/other-section cases
 * never fabricate or leak. */
#define _GNU_SOURCE
#define main bitmask_bulk_worker_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

#define MAX_KEYS 128

static host_session fixture_session;
static IMAuxDrawCallbackStruct fixture_reply;
static int fixture_ints[7];
static IMText fixture_texts[2*MAX_KEYS];
static uint16_t *le_units[2*MAX_KEYS];
static unsigned le_unit_count;
static unsigned char *captured;
static uint32_t captured_length;
static int kigo_nonempty_actual;
static int frequency_reply_fault;

/* Empirically confirmed codec-3 bitmask items and their exact stored width. */
static const struct { const char *name; unsigned width; } settings[]={
    {"句読点モード",4},
    {"スペースキー全角入力",5},
    {"固定入力確定優先",5},
    {"半角全角候補の自動追加",4},
    {"半角全角カタカナ候補の追加",2},
    {"半角全角英字候補の追加",2},
    {"半角全角数字候補の追加",2},
    {"半角全角記号候補の追加",2},
    {"後変換候補の追加",5},
    {"かな英字置換候補の追加",2},
    {"自動修復ローマ字",3},
    {"自動修復カナ",4},
    {"長音・句読点の自動置換",4},
    {"文語モードでのかな制限",3},
    {"句読点変換文字種",4},
    {"推測変換詳細モード",3},
    {"校正支援助詞連続",4},
    {"校正支援環境依存文字詳細",3},
    {"シフトスペースキー全角入力",5},
};
#define SETTINGS_COUNT (sizeof(settings)/sizeof(settings[0]))
#define KIGO_COUNT 3

static const char *le_value(const char *key)
{
    static char bits[16];
    for (unsigned i=0;i<SETTINGS_COUNT;i++) if(!strcmp(key,settings[i].name)) {
        assert(settings[i].width<sizeof(bits));
        memset(bits,'1',settings[i].width);
        bits[settings[i].width]=0;
        return bits;
    }
    return "untouched";
}

host_session *host_slot(int slot) { return slot==0 ? &fixture_session : NULL; }
/* Unused by this fixture; defined so sanitizer builds keep the link closed. */
int host_ensure_detail(uint32_t sid,uint32_t ordinal) { (void)sid;(void)ordinal;return -1; }
int host_aux_get(uint32_t sid,int index,int ni,const int *ints,int ns,IMText *texts,
                 IMAuxDrawCallbackStruct **out)
{
    assert(sid==2 && index==4 && ni==5 && ns>=2 && ns<=MAX_KEYS);
    fixture_ints[0]=7; fixture_ints[1]=2*ns-1; fixture_ints[2]=0x04300003;
    fixture_ints[3]=ints[3]; fixture_ints[4]=1; fixture_ints[5]=0; fixture_ints[6]=ns-1;
    fixture_texts[0]=texts[0];
    le_unit_count=0;
    for (int i=0;i<ns-1;i++) {
        char *key=utf8_from_units(texts[i+1].text.utf_chars,texts[i+1].char_length);assert(key);
        const char *value=le_value(key);
        if(!strcmp(key,"半角記号指定文字")||!strcmp(key,"全角記号指定文字")||
           !strcmp(key,"学習記号指定文字"))value=kigo_nonempty_actual?"LE-value":"";
        free(key);
        uint32_t n=0;uint16_t *u=*value?utf8_to_units(value,&n):NULL;assert(!*value||u);
        le_units[le_unit_count++]=u;
        fixture_texts[2*i+1]=texts[i+1];
        fixture_texts[2*i+2]=(IMText){.encoding=UTF16_CODESET,.char_length=n};
        fixture_texts[2*i+2].text.utf_chars=u;
    }
    fixture_reply.count_integer_values=7; fixture_reply.integer_values=fixture_ints;
    fixture_reply.count_string_values=2*ns-1; fixture_reply.string_values=fixture_texts;
    if(frequency_reply_fault==1)fixture_ints[3]++;
    else if(frequency_reply_fault==2&&ns>2)fixture_texts[1]=texts[2];
    else if(frequency_reply_fault==3)fixture_reply.count_string_values--;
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

static void replace_fixture(int directory,const char *content)
{
    int fd=openat(directory,"atokx3.aen",O_WRONLY|O_TRUNC|O_NOFOLLOW);assert(fd>=0);
    size_t n=strlen(content);assert(write(fd,content,n)==(ssize_t)n);close(fd);
}
/* names[0] is the section, names[1..nkeys] are keys. expected may be NULL for
 * "no reply"; otherwise each entry is the exact value that must be returned
 * (a NULL entry expects the fixture's LE value). */
static int run_query(const char **names,unsigned nkeys,const char **expected)
{
    unsigned ns=nkeys+1;
    aux_value input[MAX_KEYS];uint16_t *owned[MAX_KEYS];
    assert(ns<=MAX_KEYS);
    for(unsigned i=0;i<ns;i++){uint32_t n=0;owned[i]=utf8_to_units(names[i],&n);assert(owned[i]);input[i]=(aux_value){n,owned[i]};}
    uint32_t ints[]={5,ns,0x04200003,30,ns-1};unsigned char *data=NULL;size_t n=0;
    assert(aux_wire_encode(4,ints,5,input,ns,&data,&n)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};
    int rc=aux_get(&m,0);
    for(unsigned i=0;i<le_unit_count;i++)free(le_units[i]);
    le_unit_count=0;
    if(expected){
        assert(rc==0 && captured);
        uint32_t index,ni,outs;aux_value *values=NULL;
        assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&outs)==0);
        assert(index==4 && ni==7 && outs==2*ns-1);
        for(unsigned i=0;i<7;i++)assert(wire_u32(captured+12+4*i)==(uint32_t)fixture_ints[i]);
        char *section=utf8_from_units(values[0].units,values[0].length);
        assert(section && !strcmp(section,names[0]));free(section);
        for(unsigned i=0;i<nkeys;i++){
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

#define ALL_KEYS 106 /* nineteen bitmask targets plus 87 others (including frequency) */
static const char *ALL_NAMES[ALL_KEYS+1];
static const char *STORED[SETTINGS_COUNT]={
    "0111","10110","00000","0111","01","10","01","10","10110","01",
    "000","0111","1010","010","0101","101","1010","010","00101"};

static void test_all_nineteen_overlay(int user)
{
    replace_fixture(user,
        "[入力・変換]\n"
        "句読点モード=0111\n"
        "スペースキー全角入力=10110\n"
        "固定入力確定優先=00000\n"
        "半角全角候補の自動追加=0111\n"
        "半角全角カタカナ候補の追加=01\n"
        "半角全角英字候補の追加=10\n"
        "半角全角数字候補の追加=01\n"
        "半角全角記号候補の追加=10\n"
        "後変換候補の追加=10110\n"
        "かな英字置換候補の追加=01\n"
        "自動修復ローマ字=000\n"
        "自動修復カナ=0111\n"
        "長音・句読点の自動置換=1010\n"
        "文語モードでのかな制限=010\n"
        "句読点変換文字種=0101\n"
        "推測変換詳細モード=101\n"
        "校正支援助詞連続=1010\n"
        "校正支援環境依存文字詳細=010\n"
        "シフトスペースキー全角入力=00101\n"
        "推測変換候補の表示頻度=2\n"
        "次候補表示までの変換回数=7\n"
        "半角記号指定文字=\"!?\"\n"
        "全角記号指定文字=\"｡､･｢｣\"\n"
        "学習記号指定文字=\"!\"#$%&\\~\"\n");
    const char *expected[ALL_KEYS];
    for(unsigned i=0;i<SETTINGS_COUNT;i++)expected[i]=STORED[i];
    expected[SETTINGS_COUNT]="\"!?\"";
    expected[SETTINGS_COUNT+1]="\"｡､･｢｣\"";
    expected[SETTINGS_COUNT+2]="\"!\"#$%&\\~\"";
    for(unsigned i=SETTINGS_COUNT+KIGO_COUNT;i<ALL_KEYS;i++)expected[i]=NULL;
    expected[ALL_KEYS-2]="7"; /* candidate-count key sits before frequency */
    expected[ALL_KEYS-1]="2";
    run_query(ALL_NAMES,ALL_KEYS,expected);
}

static void test_missing_key_keeps_le(int user)
{
    replace_fixture(user,"[入力・変換]\n句読点モード=0111\n");
    const char *expected[ALL_KEYS];
    expected[0]="0111";
    for(unsigned i=1;i<ALL_KEYS;i++)expected[i]=NULL; /* LE all-ones / untouched */
    expected[SETTINGS_COUNT]="";expected[SETTINGS_COUNT+1]="";expected[SETTINGS_COUNT+2]="";
    run_query(ALL_NAMES,ALL_KEYS,expected);
}

static void test_invalid_width_fails(int user)
{
    replace_fixture(user,"[入力・変換]\nかな英字置換候補の追加=111\n");
    run_query(ALL_NAMES,ALL_KEYS,NULL);
}
static void test_invalid_frequency_fails(int user)
{
    replace_fixture(user,"[入力・変換]\n推測変換候補の表示頻度=3\n");
    run_query(ALL_NAMES,ALL_KEYS,NULL);
}

static void test_duplicate_key_fails(int user)
{
    replace_fixture(user,"[入力・変換]\n句読点モード=0111\n");
    const char *names[11]={"入力・変換","句読点モード","半角全角候補の自動追加",
        "半角全角カタカナ候補の追加","半角全角英字候補の追加","半角全角英字候補の追加",
        "半角全角数字候補の追加","半角全角記号候補の追加","後変換候補の追加",
        "かな英字置換候補の追加","漢字入力モード"};
    run_query(names,10,NULL);
}
static void test_duplicate_frequency_fails(void)
{
    const char *names[ALL_KEYS+1];
    memcpy(names,ALL_NAMES,sizeof(names));
    names[ALL_KEYS-1]="推測変換候補の表示頻度";
    run_query(names,ALL_KEYS,NULL);
}
static void test_frequency_reply_correlation_fails(void)
{
    const char *names[]={"入力・変換","推測変換候補の表示頻度","connector-unknown"};
    for(frequency_reply_fault=1;frequency_reply_fault<=3;++frequency_reply_fault)
        run_query(names,2,NULL);
    frequency_reply_fault=0;
}

static void test_other_section_not_overlaid(int user)
{
    replace_fixture(user,"[Other]\n半角全角英字候補の追加=01\n推測変換候補の表示頻度=1\n");
    const char *names[11]={"Other","句読点モード","スペースキー全角入力",
        "半角全角候補の自動追加","半角全角カタカナ候補の追加","半角全角英字候補の追加",
        "半角全角数字候補の追加","半角全角記号候補の追加","後変換候補の追加",
        "かな英字置換候補の追加","推測変換候補の表示頻度"};
    const char *expected[10]={0};
    run_query(names,10,expected); /* every value stays the LE value */
}

int main(void)
{
    char native[]="/tmp/bitmask-bulk-worker-XXXXXX";assert(mkdtemp(native));
    assert(host_native_store(native)==0);
    fixture_session.id=2; gui_role[0]=ROLE_NATIVE_PROPERTYAUX; native_gui_enabled=1;
    peer=1; request_id=1;
    int root=host_native_store_dup();assert(root>=0);assert(mkdirat(root,"users",0700)==0);
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY);assert(users>=0);
    const char *account=host_account_name();assert(account);assert(mkdirat(users,account,0700)==0);
    int user=openat(users,account,O_RDONLY|O_DIRECTORY);assert(user>=0);
    int file=openat(user,"atokx3.aen",O_CREAT|O_EXCL|O_WRONLY,0600);assert(file>=0);
    assert(write(file,"[入力・変換]\n",strlen("[入力・変換]\n"))==(ssize_t)strlen("[入力・変換]\n"));close(file);

    ALL_NAMES[0]="入力・変換";
    for(unsigned i=0;i<SETTINGS_COUNT;i++)ALL_NAMES[1+i]=settings[i].name;
    ALL_NAMES[SETTINGS_COUNT+1]="半角記号指定文字";
    ALL_NAMES[SETTINGS_COUNT+2]="全角記号指定文字";
    ALL_NAMES[SETTINGS_COUNT+3]="学習記号指定文字";
    for(unsigned i=SETTINGS_COUNT+KIGO_COUNT+1;i<=ALL_KEYS;i++) {
        char *key=malloc(40);assert(key);
        snprintf(key,40,"connector-unknown-%u",i);
        ALL_NAMES[i]=key;
    }
    free((void *)ALL_NAMES[ALL_KEYS]);
    ALL_NAMES[ALL_KEYS]=strdup("推測変換候補の表示頻度");assert(ALL_NAMES[ALL_KEYS]);
    free((void *)ALL_NAMES[ALL_KEYS-1]);
    ALL_NAMES[ALL_KEYS-1]=strdup("次候補表示までの変換回数");assert(ALL_NAMES[ALL_KEYS-1]);
    /* Nineteen masks, the three narrow string keys, the candidate threshold,
     * and the prediction frequency coexist in one GUI bulk Get. */

    test_all_nineteen_overlay(user);
    test_frequency_reply_correlation_fails();
    const char *duplicate_kigo[ALL_KEYS+1];
    memcpy(duplicate_kigo,ALL_NAMES,sizeof(duplicate_kigo));
    duplicate_kigo[SETTINGS_COUNT+2]=duplicate_kigo[SETTINGS_COUNT+1];
    run_query(duplicate_kigo,ALL_KEYS,NULL);
    test_missing_key_keeps_le(user);
    test_invalid_width_fails(user);
    test_invalid_frequency_fails(user);
    test_duplicate_key_fails(user);
    test_duplicate_frequency_fails();
    test_other_section_not_overlaid(user);
    /* Normal input roles must never inherit the profile-backed GUI adapter. */
    gui_role[0]=ROLE_NORMAL;
    const char *expected[ALL_KEYS]={0};
    expected[SETTINGS_COUNT]="";expected[SETTINGS_COUNT+1]="";expected[SETTINGS_COUNT+2]="";
    replace_fixture(user,"[入力・変換]\n句読点モード=0111\n推測変換候補の表示頻度=2\n");
    run_query(ALL_NAMES,ALL_KEYS,expected);
    gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    kigo_nonempty_actual=1;
    replace_fixture(user,"[入力・変換]\n半角記号指定文字=invalid\n");
    const char *keep_actual[ALL_KEYS]={0};
    keep_actual[SETTINGS_COUNT]="LE-value";keep_actual[SETTINGS_COUNT+1]="LE-value";keep_actual[SETTINGS_COUNT+2]="LE-value";
    run_query(ALL_NAMES,ALL_KEYS,keep_actual);
    kigo_nonempty_actual=0;
    replace_fixture(user,"[入力・変換]\n半角記号指定文字=!? \n");
    run_query(ALL_NAMES,ALL_KEYS,NULL);
    test_all_nineteen_overlay(user);
    /* A response adapter must not bypass the anchored-file protections. */
    assert(fchmodat(user,"atokx3.aen",0644,0)==0);
    run_query(ALL_NAMES,ALL_KEYS,NULL);
    assert(fchmodat(user,"atokx3.aen",0600,0)==0);
    test_all_nineteen_overlay(user);

    close(user);close(users);close(root);
    for(unsigned i=SETTINGS_COUNT+KIGO_COUNT+1;i<=ALL_KEYS;i++)free((void *)ALL_NAMES[i]);
    puts("PASS bulk worker: 106-key bulk includes nineteen masks, three kigo keys, candidate threshold and prediction frequency; missing/invalid/duplicate/role/section isolation");
    return 0;
}
