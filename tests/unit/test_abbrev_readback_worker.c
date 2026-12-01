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
static UTFCHAR keep[]={'k','e','e','p'};
static UTFCHAR old[]={'O','N',',','1',',','o','l','d','.','d','a','r',','};
host_session *host_slot(int n) { return n==0?&fixture:NULL; }
int host_aux_get(uint32_t sid,int index,int ni,const int *v,int ns,IMText *s,IMAuxDrawCallbackStruct **out)
{
    assert(sid==2 && index==4 && ni==5 && ns>=2 && ns<=39);
    if(host_failure)return -1;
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
    (void)fd;(void)req;assert(type==W_AUX_REPLY && sid==2 && !captured);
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
static void query_all_slots(int bad)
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
    query("省入力データ","システムデータ１","ON,1,fixture.dar,",0);
    /* All and only the 30 canonical fullwidth system slots. */
    const char *digits[]={"０","１","２","３","４","５","６","７","８","９"};
    char complete[8192]="[省入力データ]\n";size_t used=strlen(complete);
    for(unsigned n=1;n<=30;++n) used+=(size_t)snprintf(complete+used,sizeof(complete)-used,
        "システムデータ%s%s=ON,1,slot%u.dar,合成%u\n",n>=10?digits[n/10]:"",digits[n%10],n,n);
    assert(used<sizeof(complete));profile(user,complete);
    query_all_slots(0);
    /* Real-machine failure was a three-field saved value. Accept a missing
     * display label without changing the stored bytes or the canonical Get. */
    char short_values[8192]="[省入力データ]\n";size_t short_used=strlen(short_values);
    for(unsigned n=1;n<=30;++n)short_used+=(size_t)snprintf(short_values+short_used,sizeof(short_values)-short_used,
        "システムデータ%s%s=ON,1,slot%u.dar%s\n",n>=10?digits[n/10]:"",digits[n%10],n,(n&1)?"":",合成表示名");
    assert(short_used<sizeof(short_values));profile(user,short_values);query_all_slots(0);
    assert_profile_bytes(user,short_values);profile(user,complete);
    /* Reject a bad final slot after allocating the first 29 overlays, without
     * emitting a partial reply or retaining allocations across the next Get. */
    char malformed[8192];memcpy(malformed,complete,used+1);
    char *last=strstr(malformed,"システムデータ３０=");assert(last);
    strcpy(last,"システムデータ３０=ON,1,SECRET.dar,SECRET,invalid\n");
    profile(user,malformed);query_all_slots(1);
    profile(user,complete);query_all_slots(0);
    for(unsigned n=1;n<=30;++n) {
        char key[80],expected[80];snprintf(key,sizeof(key),"システムデータ%s%s",n>=10?digits[n/10]:"",digits[n%10]);
        snprintf(expected,sizeof(expected),"ON,1,slot%u.dar,",n);query("省入力データ",key,expected,0);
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
    query("省入力データ","システムデータ１","OFF,1,Second Fixture.DAR,",0);
    profile(user,"[省入力データ]\nシステムデータ１=\n");query("省入力データ","システムデータ１","",0);
    profile(user,"[省入力データ]\nユーザーデータ=preserve\n");query("省入力データ","システムデータ１","ON,1,old.dar,",0);
    profile(user,"[省入力データ]\nシステムデータ１=ON,1,fixture.dar,合成\n");
    expected_reason="";query("省入力データ","システムデータ１","ON,1,fixture.dar,",0);
    expected_reason="abbrev_profile";
    assert(!fchmodat(user,"atokx3.aen",0644,0));query("省入力データ","システムデータ１","",1);
    expected_reason="dicset_reply";query("Other","システムデータ１","",1);
    expected_reason=NULL;
    close(user);close(users);close(root);
    puts("PASS abbreviation readback: 30 system slots, formatter, live update/deletion, role and correlation");
    return 0;
}
