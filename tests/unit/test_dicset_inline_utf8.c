/* Exercise dicset_get_reply through the real worker translation unit with a
 * synthetic native-store profile. No product assets or dictionaries. */
#define _GNU_SOURCE
#define main dicset_inline_probe3_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

static host_session fixture;
static IMAuxDrawCallbackStruct reply;
static int reply_ints[7];
static IMText reply_texts[3];
static unsigned char *captured;
static uint32_t captured_length;

host_session *host_slot(int n) { return n==0?&fixture:NULL; }
int host_ensure_detail(uint32_t sid,uint32_t ordinal)
{ (void)sid;(void)ordinal;return -1; }
int host_aux_get(uint32_t sid,int index,int ni,const int *v,int ns,IMText *s,IMAuxDrawCallbackStruct **out)
{
    assert(sid==2 && index==4 && ni==5 && ns==2);
    reply_ints[0]=7;reply_ints[1]=3;reply_ints[2]=0x04300003;
    reply_ints[3]=v[3];reply_ints[4]=1;reply_ints[5]=0;reply_ints[6]=1;
    memset(reply_texts,0,sizeof(reply_texts));
    reply_texts[0]=s[0];reply_texts[1]=s[1];
    reply_texts[2].encoding=UTF16_CODESET;
    reply=(IMAuxDrawCallbackStruct){"fixture",4,7,reply_ints,3,reply_texts};
    *out=&reply;return 0;
}
void host_aux_get_done(uint32_t sid) { assert(sid==2); }
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n) { p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *p,uint32_t n)
{
    (void)fd;(void)req;assert(type==W_AUX_REPLY && sid==2 && !captured);
    captured=malloc(n);assert(captured);memcpy(captured,p,n);captured_length=n;return 0;
}
/* Before sharing, dicset_get_reply's inline decoder could materialize more
 * than 32768 UTF-16 units and the later wire encode rejected them as
 * reason=encode. The shared helper rejects that value earlier as
 * reason=dicset_reply. Separately, utf8_to_units itself returns NULL above
 * 65536 bytes; that wrapper has no diagnostic contract. */
static void query(const char *label,uint32_t expected_length,int accepted)
{
    const char *section="辞書セット１",*key="システム辞書１";
    uint16_t *owned[2];aux_value input[2];uint32_t n0=0,n1=0;
    owned[0]=utf8_to_units(section,&n0);assert(owned[0]);
    owned[1]=utf8_to_units(key,&n1);assert(owned[1]);
    input[0]=(aux_value){n0,owned[0]};input[1]=(aux_value){n1,owned[1]};
    uint32_t ints[]={5,2,0x04200003,0xfedcba98u,1};unsigned char *data=NULL;size_t bytes=0;
    assert(!aux_wire_encode(4,ints,5,input,2,&data,&bytes));
    wire_message m={W_AUX_GET,1,2,(uint32_t)bytes,data};
    FILE *diag=tmpfile();assert(diag);
    fflush(stderr);int saved=dup(STDERR_FILENO);assert(saved>=0);
    assert(dup2(fileno(diag),STDERR_FILENO)>=0);
    int rc=aux_get(&m,0);
    fflush(stderr);assert(dup2(saved,STDERR_FILENO)>=0);close(saved);
    rewind(diag);char text[512]={0};size_t count=fread(text,1,sizeof(text)-1,diag);
    assert(!ferror(diag));assert(count<sizeof(text)-1);fclose(diag);
    printf("%-34s rc=%d ",label,rc);
    if(!rc && captured) {
        uint32_t index,ni,ns;aux_value *values=NULL;
        assert(!aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns));
        assert(accepted && values[2].length==expected_length);
        printf("ok value_length=%u\n",values[2].length);
        aux_wire_values_free(values,ns);
    } else {
        assert(!accepted && rc<0 && !captured);
        assert(strstr(text,"reason=dicset_reply"));
        char *p=strstr(text,"reason=");char reason[64]="(none)";
        if(p){p+=7;size_t k=0;while(p[k]&&p[k]!=' '&&p[k]!='\n'&&k<sizeof(reason)-1){reason[k]=p[k];++k;}reason[k]=0;}
        printf("fail reason=%s\n",reason);
    }
    free(captured);captured=NULL;free(data);free(owned[0]);free(owned[1]);
}
static void profile_raw(int user,const char *bytes,size_t n)
{
    const char *prefix="[辞書セット１]\nシステム辞書１=";
    size_t pn=strlen(prefix);
    char *buf=malloc(pn+n+2);assert(buf);
    memcpy(buf,prefix,pn);memcpy(buf+pn,bytes,n);buf[pn+n]='\n';
    int fd=openat(user,"atokx3.aen",O_WRONLY|O_TRUNC|O_NOFOLLOW);assert(fd>=0);
    assert(write(fd,buf,pn+n+1)==(ssize_t)(pn+n+1));close(fd);free(buf);
}
int main(void)
{
    char path[]="/tmp/dicset-inline3-XXXXXX";assert(mkdtemp(path));assert(!host_native_store(path));
    fixture.id=2;gui_role[0]=ROLE_NATIVE_PROPERTYAUX;native_gui_enabled=1;peer=1;request_id=1;
    int root=host_native_store_dup();assert(root>=0);assert(!mkdirat(root,"users",0700));
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY);assert(users>=0);
    const char *account=host_account_name();assert(account);assert(!mkdirat(users,account,0700));
    int user=openat(users,account,O_RDONLY|O_DIRECTORY);assert(user>=0);
    int fd=openat(user,"atokx3.aen",O_CREAT|O_EXCL|O_WRONLY,0600);assert(fd>=0);close(fd);

    char a[3]={(char)0xe3,(char)0x81,(char)0x82};   /* U+3042 HIRAGANA A */
    char s[4]={(char)0xf0,(char)0x9f,(char)0x98,(char)0x80}; /* U+1F600 */
    char ascii='x';
    struct { const char *label; unsigned chars; size_t unit; int astral; int ascii; } cases[]={
        {"ASCII 32768",32768,1,0,1},
        {"ASCII 32769",32769,1,0,1},
        {"BMP 21845 (65535B,21845u)",21845,3,0,0},
        {"BMP 21846 (65538B,21846u)",21846,3,0,0},
        {"BMP 32768 (98304B,32768u)",32768,3,0,0},
        {"BMP 32769 (98307B,32769u)",32769,3,0,0},
        {"astral 16384 (65536B,32768u)",16384,4,1,0},
        {"astral 16385 (65540B,32770u)",16385,4,1,0},
    };
    for(size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        size_t bytes=cases[i].unit*cases[i].chars;
        char *buf=malloc(bytes);assert(buf);
        for(unsigned k=0;k<cases[i].chars;++k)
            memcpy(buf+k*cases[i].unit,cases[i].ascii?&ascii:(cases[i].astral?s:a),cases[i].unit);
        profile_raw(user,buf,bytes);
        uint32_t units=cases[i].astral?cases[i].chars*2:cases[i].chars;
        query(cases[i].label,units,units<=32768);
        free(buf);
    }
    /* The old wrapper retains its byte cap and empty-input rejection. */
    uint32_t length=0;
    char *legacy=malloc(65539);assert(legacy);
    for(size_t i=0;i<21846;++i)memcpy(legacy+3*i,a,3);
    legacy[65538]=0;
    assert(!utf8_to_units(legacy,&length));free(legacy);
    assert(!utf8_to_units("",&length));
    /* bounded decoder takes a C string: NUL ends the input, so this returns
     * the valid prefix, not a rejection. The profile input layer must reject
     * embedded NUL when it arrives in actual profile bytes. */
    char nul_boundary[]={'a',0,'b',0};
    uint16_t *units=utf8_to_units_bounded(nul_boundary,&length,3);
    assert(units&&length==1&&units[0]=='a');free(units);
    const char profile_nul[]={'a',0,'b'};
    profile_raw(user,profile_nul,sizeof(profile_nul));
    query("profile embedded NUL",0,0);
    const char invalid_profile[]={ (char)0xff };
    profile_raw(user,invalid_profile,sizeof(invalid_profile));
    query("profile invalid UTF-8",0,0);
    const char *invalid[]={"\xc0\x80","\xed\xa0\x80","\xf4\x90\x80\x80","\xe3\x81"};
    for(size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i)
        assert(!utf8_to_units_bounded(invalid[i],&length,16));
    assert(!unlinkat(user,"atokx3.aen",0));
    close(user);assert(!unlinkat(users,account,AT_REMOVEDIR));
    close(users);assert(!unlinkat(root,"users",AT_REMOVEDIR));
    unlinkat(root,".connector-lock",0);
    close(root);assert(!rmdir(path));
    return 0;
}
