/* Synthetic data only. Exercise the production AUX_GET path, not a formatter
 * detached from its role, profile-file and reply-correlation checks. */
#define _GNU_SOURCE
#define main abbrev_worker_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
int host_ensure_detail(uint32_t id,uint32_t ordinal){(void)id;(void)ordinal;return -1;}
#include <assert.h>

static host_session fixture;
static IMAuxDrawCallbackStruct reply;
static int reply_ints[7], tamper, stale_values;
static IMText reply_texts[80];
static unsigned char *captured;
static uint32_t captured_length;
static const char *expected_reason;
static const char *expected_detail;
static unsigned expected_fields;
static int host_failure;
static unsigned host_get_calls;
static UTFCHAR keep[]={'k','e','e','p'};
static UTFCHAR old[]={'O','N',',','1',',','o','l','d','.','d','a','r',','};
host_session *host_slot(int n) { return n==0?&fixture:NULL; }
int host_aux_get(uint32_t sid,int index,int ni,const int *v,int ns,IMText *s,IMAuxDrawCallbackStruct **out)
{
    assert(sid==2 && index==4 && ns<=39);
    ++host_get_calls;
    if(host_failure)return -1;
    if((uint32_t)v[2]==0x04200004u||(uint32_t)v[2]==0x0420000au) {
        int finish=(uint32_t)v[2]==0x0420000au;
        assert(ni==(finish?4:5));
        assert(finish?ns==0:ns>=2);
        reply_ints[0]=6;reply_ints[1]=0;reply_ints[2]=(uint32_t)v[2]+0x00100000u;
        reply_ints[3]=v[3];reply_ints[4]=1;reply_ints[5]=0;
        reply=(IMAuxDrawCallbackStruct){"fixture",4,6,reply_ints,0,NULL};
        *out=&reply;return 0;
    }
    assert(ns>=2);
    reply_ints[0]=7;reply_ints[1]=2*ns-1;reply_ints[2]=0x04300003;
    reply_ints[3]=v[3]+(tamper==1);reply_ints[4]=tamper==4?0:1;
    reply_ints[5]=0;reply_ints[6]=ns-1;
    memset(reply_texts,0,sizeof(reply_texts));reply_texts[0]=s[tamper==2?1:0];
    for(int i=1;i<ns;++i) {
        reply_texts[2*i-1]=s[tamper==3?0:i];
        reply_texts[2*i].encoding=UTF16_CODESET;
        aux_value name={s[i].char_length,s[i].text.utf_chars};
        if(units_name_eq(&name,"ユーザーデータ") || units_name_eq(&name,"x-unknown")) {
            reply_texts[2*i].text.utf_chars=keep;reply_texts[2*i].char_length=4;
        } else if(stale_values) {
            reply_texts[2*i].text.utf_chars=old;reply_texts[2*i].char_length=13;
        }
    }
    reply=(IMAuxDrawCallbackStruct){"fixture",4,7,reply_ints,2*ns-1,reply_texts};
    *out=&reply;return 0;
}
void host_aux_get_done(uint32_t sid) { assert(sid==2); }
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n)
{ p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *p,uint32_t n)
{
    (void)fd;(void)req;assert(type==W_AUX_REPLY&&sid==2&&!captured);
    captured=malloc(n);assert(captured);memcpy(captured,p,n);captured_length=n;return 0;
}
static void query(const char *section,const char *key,const char *expected,int bad)
{
    const char *names[]={section,key,"ユーザーデータ","x-unknown"};
    uint16_t *owned[4];aux_value input[4];
    for(unsigned i=0;i<4;++i) {
        uint32_t n=0;owned[i]=utf8_to_units(names[i],&n);assert(owned[i]);input[i]=(aux_value){n,owned[i]};
    }
    uint32_t ints[]={5,4,0x04200003,0xfedcba98u,3};unsigned char *data=NULL;size_t bytes=0;
    assert(aux_wire_encode(4,ints,5,input,4,&data,&bytes)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)bytes,data};
    FILE *diagnostic=NULL;int saved_stderr=-1;
    if(expected_reason) {
        diagnostic=tmpfile();assert(diagnostic);
        fflush(stderr);saved_stderr=dup(STDERR_FILENO);assert(saved_stderr>=0);
        assert(dup2(fileno(diagnostic),STDERR_FILENO)>=0);
    }
    int rc=aux_get(&m,0);
    if(expected_reason) {
        fflush(stderr);assert(dup2(saved_stderr,STDERR_FILENO)>=0);close(saved_stderr);
        rewind(diagnostic);char actual[512]={0},expected[256];
        size_t count=fread(actual,1,sizeof(actual)-1,diagnostic);assert(!ferror(diagnostic));
        assert(count<sizeof(actual)-1);fclose(diagnostic);
        if(*expected_reason)snprintf(expected,sizeof(expected),"ATOK detail component=aux_failure event=failed reason=%s%s%s\n",expected_reason,expected_detail?" detail=":"",expected_detail?expected_detail:"");
        else expected[0]=0;
        if(expected_fields)snprintf(expected,sizeof(expected),"ATOK detail component=aux_failure event=failed reason=%s detail=%s fields=%u\n",expected_reason,expected_detail,expected_fields);
        if(strcmp(actual,expected))fprintf(stderr,"failure diagnostic mismatch: expected=%s actual=%s",expected,actual);
        assert(!strcmp(actual,expected));
    }
    if(bad) assert(rc<0 && !captured);
    else {
        assert(!rc && captured);uint32_t index,ni,ns;aux_value *values=NULL;
        assert(!aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns));
        assert(index==4 && ni==7 && ns==7);
        const uint32_t *v=(const uint32_t *)captured;
        (void)v;
        for(unsigned i=0;i<4;++i) assert(units_same(i?&values[2*i-1]:&values[0],&input[i]));
        char *actual=utf8_from_units(values[2].units,values[2].length);assert(actual);
        if(strcmp(actual,expected))fprintf(stderr,"abbrev readback mismatch key=%s expected=%s actual=%s\n",key,expected,actual);
        assert(!strcmp(actual,expected));free(actual);
        for(unsigned i=4;i<=6;i+=2) {
            actual=utf8_from_units(values[i].units,values[i].length);assert(actual&&!strcmp(actual,"keep"));free(actual);
        }
        aux_wire_values_free(values,ns);
    }
    free(captured);captured=NULL;free(data);for(unsigned i=0;i<4;++i)free(owned[i]);
}
static int save_abbrev_value(const char *key,const char *value)
{
    const char *names[]={"省入力データ",key,value};
    uint16_t *owned[3];aux_value texts[3];
    for(unsigned i=0;i<3;++i) {
        uint32_t length=0;owned[i]=utf8_to_units(names[i],&length);assert(owned[i]);
        texts[i]=(aux_value){length,owned[i]};
    }
    uint32_t ints[]={5,3,0x04200004,30,1};
    assert(!kana_save_allowed(ints,5,texts,3,1)); /* fresh kana Save excludes this section */
    unsigned char *data=NULL;size_t bytes=0;
    assert(!aux_wire_encode(4,ints,5,texts,3,&data,&bytes));
    wire_message m={W_NATIVE_SAVE,1,2,(uint32_t)bytes,data};
    unsigned calls=host_get_calls;
    int rc=aux_get(&m,2);
    if(rc<0)assert(host_get_calls==calls&&!captured);
    else assert(host_get_calls==calls+1&&captured);
    free(captured);captured=NULL;free(data);
    for(unsigned i=0;i<3;++i)free(owned[i]);
    return rc<0?-1:0;
}
static void finish_native_save(void)
{
    uint32_t ints[]={4,0,0x0420000a,0};
    unsigned char *data=NULL;size_t bytes=0;
    assert(!aux_wire_encode(4,ints,4,NULL,0,&data,&bytes));
    wire_message m={W_NATIVE_SAVE,1,2,(uint32_t)bytes,data};
    assert(aux_get(&m,2)==0&&captured);
    free(captured);captured=NULL;free(data);
}
static void profile(int directory,const char *contents)
{
    int fd=openat(directory,"atokx3.aen",O_WRONLY|O_TRUNC|O_NOFOLLOW);assert(fd>=0);
    assert(write(fd,contents,strlen(contents))==(ssize_t)strlen(contents));close(fd);
}
static void assert_profile_bytes(int directory,const char *expected)
{
    int fd=openat(directory,"atokx3.aen",O_RDONLY|O_NOFOLLOW);assert(fd>=0);
    char actual[8192];ssize_t n=read(fd,actual,sizeof(actual));assert(n>=0);
    assert((size_t)n==strlen(expected)&&!memcmp(actual,expected,(size_t)n));close(fd);
}
/* mode 0: no saved labels, mode 1: every slot has 合成N, mode 2: the mixed
 * three/four-field fixture where only even slot numbers carry a label. */
static void query_all_slots(int bad,int mode)
{
    const char *digits[]={"０","１","２","３","４","５","６","７","８","９"};
    aux_value input[32];uint16_t *owned[32];
    for(unsigned i=0;i<32;++i) {
        char key[80];
        if(i==0)snprintf(key,sizeof(key),"省入力データ");
        else if(i==1)snprintf(key,sizeof(key),"ユーザーデータ");
        else {unsigned n=i-1;snprintf(key,sizeof(key),"システムデータ%s%s",n>=10?digits[n/10]:"",digits[n%10]);}
        uint32_t length=0;owned[i]=utf8_to_units(key,&length);assert(owned[i]);
        input[i]=(aux_value){length,owned[i]};
    }
    uint32_t ints[]={5,32,0x04200003,2,31};unsigned char *data=NULL;size_t bytes=0;
    assert(!aux_wire_encode(4,ints,5,input,32,&data,&bytes));
    wire_message message={W_AUX_GET,12,2,(uint32_t)bytes,data};
    int rc=aux_get(&message,0);
    if(bad) {
        assert(rc<0&&!captured);free(data);
        for(unsigned i=0;i<32;++i)free(owned[i]);
        return;
    }
    assert(!rc&&captured);
    uint32_t index,ni,ns;aux_value *values=NULL;
    assert(!aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns));
    assert(index==4&&ni==7&&ns==63&&units_same(&values[0],&input[0]));
    for(unsigned i=1;i<32;++i) {
        assert(units_same(&values[2*i-1],&input[i]));
        char expected[80];
        if(i==1)snprintf(expected,sizeof(expected),"keep");
        else if(mode==1)snprintf(expected,sizeof(expected),"ON,1,slot%u.dar,合成%u",i-1,i-1);
        else if(mode==2&&(i&1))snprintf(expected,sizeof(expected),"ON,1,slot%u.dar,合成表示名",i-1);
        else snprintf(expected,sizeof(expected),"ON,1,slot%u.dar,",i-1);
        char *actual=utf8_from_units(values[2*i].units,values[2*i].length);
        assert(actual&&!strcmp(actual,expected));free(actual);
    }
    aux_wire_values_free(values,ns);free(captured);captured=NULL;free(data);
    for(unsigned i=0;i<32;++i)free(owned[i]);
}
int main(void)
{
    char path[]="/tmp/abbrev-worker-XXXXXX";assert(mkdtemp(path));assert(!host_native_store(path));
    fixture.id=2;gui_role[0]=ROLE_NATIVE_PROPERTYAUX;native_gui_enabled=1;peer=1;request_id=1;
    int root=host_native_store_dup();assert(root>=0);assert(!mkdirat(root,"users",0700));
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY);assert(users>=0);
    const char *account=host_account_name();assert(account);assert(!mkdirat(users,account,0700));
    int user=openat(users,account,O_RDONLY|O_DIRECTORY);assert(user>=0);
    int fd=openat(user,"atokx3.aen",O_CREAT|O_EXCL|O_WRONLY,0600);assert(fd>=0);close(fd);
    profile(user,"[省入力データ]\nシステムデータ１=ON,1,fixture.dar,合成データ\n");
    query("省入力データ","システムデータ１","ON,1,fixture.dar,合成データ",0);
    /* The measured 28-byte systemdic prefix permits a 231-byte basename in
     * the 260-byte LE path buffer. Exercise 231/232 with a maximum label. */
    char boundary_value[1024],boundary_profile[2048],expected_boundary[1024];
    memset(expected_boundary,'b',231);
    memcpy(expected_boundary+231,",",1);
    memset(expected_boundary+232,'l',255);
    expected_boundary[487]=0;
    int boundary_n=snprintf(boundary_value,sizeof(boundary_value),"ON,1,%.*s,%.*s",
                            231,expected_boundary,255,expected_boundary+232);
    assert(boundary_n>0&&(size_t)boundary_n<sizeof(boundary_value));
    boundary_n=snprintf(boundary_profile,sizeof(boundary_profile),
                        "[省入力データ]\nシステムデータ１=%s\n",boundary_value);
    assert(boundary_n>0&&(size_t)boundary_n<sizeof(boundary_profile));
    profile(user,boundary_profile);
    snprintf(boundary_value,sizeof(boundary_value),"ON,1,%.*s,%.*s",
             231,expected_boundary,255,expected_boundary+232);
    query("省入力データ","システムデータ１",boundary_value,0);
    memset(expected_boundary+231,'b',232);
    boundary_n=snprintf(boundary_value,sizeof(boundary_value),"ON,1,%.*s,%.*s",
                        232,expected_boundary,255,expected_boundary+232);
    assert(boundary_n>0&&(size_t)boundary_n<sizeof(boundary_value));
    boundary_n=snprintf(boundary_profile,sizeof(boundary_profile),
                        "[省入力データ]\nシステムデータ１=%s\n",boundary_value);
    assert(boundary_n>0&&(size_t)boundary_n<sizeof(boundary_profile));
    profile(user,boundary_profile);
    expected_reason="abbrev_value";expected_detail="basename_length";
    query("省入力データ","システムデータ１","",1);
    expected_reason=NULL;expected_detail=NULL;
    memset(expected_boundary,'b',250);expected_boundary[250]=0;
    boundary_n=snprintf(boundary_value,sizeof(boundary_value),"ON,1,%s,",expected_boundary);
    assert(boundary_n>0&&(size_t)boundary_n<sizeof(boundary_value));
    boundary_n=snprintf(boundary_profile,sizeof(boundary_profile),
                        "[省入力データ]\nシステムデータ１=%s\n",boundary_value);
    assert(boundary_n>0&&(size_t)boundary_n<sizeof(boundary_profile));
    profile(user,boundary_profile);
    expected_reason="abbrev_value";expected_detail="basename_length";
    query("省入力データ","システムデータ１","",1);
    expected_reason=NULL;expected_detail=NULL;
    /* All and only the 30 canonical fullwidth system slots. */
    const char *digits[]={"０","１","２","３","４","５","６","７","８","９"};
    char complete[8192]="[省入力データ]\n";size_t used=strlen(complete);
    for(unsigned n=1;n<=30;++n) used+=(size_t)snprintf(complete+used,sizeof(complete)-used,
        "システムデータ%s%s=ON,1,slot%u.dar,合成%u\n",n>=10?digits[n/10]:"",digits[n%10],n,n);
    assert(used<sizeof(complete));profile(user,complete);
    query_all_slots(0,1);
    /* Real-machine failure was a three-field saved value. Accept a missing
     * display label without changing the stored bytes; three fields keep the
     * canonical trailing comma and a present label is read back. */
    char short_values[8192]="[省入力データ]\n";size_t short_used=strlen(short_values);
    for(unsigned n=1;n<=30;++n)short_used+=(size_t)snprintf(short_values+short_used,sizeof(short_values)-short_used,
        "システムデータ%s%s=ON,1,slot%u.dar%s\n",n>=10?digits[n/10]:"",digits[n%10],n,(n&1)?"":",合成表示名");
    assert(short_used<sizeof(short_values));profile(user,short_values);query_all_slots(0,2);
    assert_profile_bytes(user,short_values);profile(user,complete);
    /* Reject a bad final slot after allocating the first 29 overlays, without
     * emitting a partial reply or retaining allocations across the next Get. */
    char malformed[8192];memcpy(malformed,complete,used+1);
    char *last=strstr(malformed,"システムデータ３０=");assert(last);
    strcpy(last,"システムデータ３０=ON,1,SECRET.dar,SECRET,invalid\n");
    profile(user,malformed);query_all_slots(1,0);
    profile(user,complete);query_all_slots(0,1);
    for(unsigned n=1;n<=30;++n) {
        char key[80],expected[80];snprintf(key,sizeof(key),"システムデータ%s%s",n>=10?digits[n/10]:"",digits[n%10]);
        snprintf(expected,sizeof(expected),"ON,1,slot%u.dar,合成%u",n,n);query("省入力データ",key,expected,0);
    }
    query("省入力データ","システムデータ０","",0);
    query("省入力データ","システムデータ３１","",0);
    query("省入力データ","システムデータ1","",0);
    query("省入力データ","システムデータ０１","",0);
    query("Other","システムデータ１","",0);
    gui_role[0]=ROLE_NORMAL;query("省入力データ","システムデータ１","",0);gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    /* Failure categories are fixed metadata even with IPC_DIAG disabled. No
     * profile value, section, key, path, errno text or request payload is logged. */
    ipc_diag=0;expected_reason="abbrev_reply";
    for(tamper=1;tamper<=4;++tamper)query("省入力データ","システムデータ１","",1);
    tamper=0;expected_reason="host_get";host_failure=1;
    query("省入力データ","システムデータ１","",1);host_failure=0;
    expected_reason="abbrev_value";
    expected_detail="fieldcount";
    expected_fields=5;
    profile(user,"[省入力データ]\nシステムデータ１=ON,1,SECRET.dar,SECRET,invalid\n");
    query("省入力データ","システムデータ１","",1);
    const struct { const char *value; const char *detail; } bad_values[]={
        {"ON,1","fieldcount"},
        {"INVALID,1,SECRET.dar,SECRET","flag"},
        {"ON,2,SECRET.dar,SECRET","type"},
        {"OFF,1,,","basename_empty"},
        {"ON,1,SECRET.dar,SECRET\tlabel","control"},
    };
    for(size_t i=0;i<sizeof(bad_values)/sizeof(bad_values[0]);++i) {
        char text[512];snprintf(text,sizeof(text),"[省入力データ]\nシステムデータ１=%s\n",bad_values[i].value);
        profile(user,text);expected_detail=bad_values[i].detail;
        expected_fields=i==0?2:0;
        query("省入力データ","システムデータ１","",1);
    }
    expected_detail=NULL;
    expected_fields=0;
    expected_reason=NULL;
    tamper=0;stale_values=1;
    const char short_saved[]="[省入力データ]\nシステムデータ１=OFF,1,Second Fixture.DAR\nユーザーデータ=preserve\n[Other]\nkey=keep\n";
    profile(user,short_saved);expected_reason="";
    query("省入力データ","システムデータ１","OFF,1,Second Fixture.DAR,",0);
    assert_profile_bytes(user,short_saved);expected_reason=NULL;
    profile(user,"[省入力データ]\nシステムデータ１=OFF,1,Second Fixture.DAR,変更した表示名\n");
    query("省入力データ","システムデータ１","OFF,1,Second Fixture.DAR,変更した表示名",0);
    profile(user,"[省入力データ]\nシステムデータ１=\n");query("省入力データ","システムデータ１","",0);
    profile(user,"[省入力データ]\nユーザーデータ=preserve\n");query("省入力データ","システムデータ１","ON,1,old.dar,",0);
    profile(user,"[省入力データ]\nシステムデータ１=ON,1,fixture.dar,合成\n");
    expected_reason="";query("省入力データ","システムデータ１","ON,1,fixture.dar,合成",0);
    /* Native GUI Save rejects values over 231 before calling the LE host. */
    allow_native_save=1;native_gui_enabled=1;
    char save_base[233];memset(save_base,'s',231);save_base[231]=0;
    char save_value[600];snprintf(save_value,sizeof(save_value),"ON,1,%s,label",save_base);
    unsigned calls_before_save=host_get_calls;
    assert(save_abbrev_value("システムデータ１",save_value)==0);
    assert(host_get_calls==calls_before_save+1);
    memset(save_base,'s',232);save_base[232]=0;
    snprintf(save_value,sizeof(save_value),"ON,1,%s,label",save_base);
    profile(user,"[省入力データ]\nシステムデータ１=ON,1,unchanged.dar,\n");
    const char unchanged[]="[省入力データ]\nシステムデータ１=ON,1,unchanged.dar,\n";
    calls_before_save=host_get_calls;
    assert(save_abbrev_value("システムデータ１",save_value)<0);
    assert(host_get_calls==calls_before_save);
    assert_profile_bytes(user,unchanged);
    finish_native_save();
    /* Fresh kana Save cannot carry this section and never reaches this native
     * guard; its existing policy remains responsible for its allowed keys. */
    allow_native_save=0;
    /* A reordered saved file must still pair each canonical key with its own
     * label; the reply order stays the request order. */
    profile(user,"[省入力データ]\nシステムデータ３=OFF,1,third.dar,三番目\n"
                "システムデータ１=ON,1,first.dar,最初\n");
    query("省入力データ","システムデータ１","ON,1,first.dar,最初",0);
    query("省入力データ","システムデータ３","OFF,1,third.dar,三番目",0);
    /* The display-name bound is fail-closed: the 255-byte boundary is kept and
     * 256 bytes rejects the whole Get instead of returning a partial label. */
    char long_label[257];
    memset(long_label,'a',255);long_label[255]=0;
    char text[512];snprintf(text,sizeof(text),"[省入力データ]\nシステムデータ１=ON,1,long.dar,%s\n",long_label);
    profile(user,text);
    char expected_long[512];snprintf(expected_long,sizeof(expected_long),"ON,1,long.dar,%s",long_label);
    query("省入力データ","システムデータ１",expected_long,0);
    memset(long_label,'a',256);long_label[256]=0;
    snprintf(text,sizeof(text),"[省入力データ]\nシステムデータ１=ON,1,long.dar,%s\n",long_label);
    profile(user,text);expected_reason="abbrev_value";expected_detail="label_length";expected_fields=0;
    query("省入力データ","システムデータ１","",1);
    expected_reason=NULL;expected_detail=NULL;
    /* Invalid UTF-8 is rejected before a label can be exposed. */
    profile(user,"[省入力データ]\nシステムデータ１=ON,1,base.dar,\xff\n");
    expected_reason="abbrev_profile";query("省入力データ","システムデータ１","",1);
    expected_reason=NULL;
    expected_reason="abbrev_profile";
    assert(!fchmodat(user,"atokx3.aen",0644,0));query("省入力データ","システムデータ１","",1);
    expected_reason="dicset_reply";query("Other","システムデータ１","",1);
    expected_reason=NULL;
    close(user);close(users);close(root);
    puts("PASS abbreviation readback: 30 system slots, formatter, live update/deletion, role and correlation");
    return 0;
}
