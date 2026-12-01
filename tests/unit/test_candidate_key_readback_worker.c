/* Synthetic store and host only: the ordinary-role fixed query must never
 * enter the synchronous LE AUX path. */
#define _GNU_SOURCE
#define main candidate_key_worker_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

static host_session fixture;
static unsigned host_get_calls, sent;
static unsigned char *captured;
static uint32_t captured_length;

host_session *host_slot(int slot) { return slot==0?&fixture:NULL; }
int host_ensure_detail(uint32_t sid,uint32_t ordinal)
{ (void)sid;(void)ordinal;return -1; }
int host_aux_get(uint32_t sid,int index,int ni,const int *ints,int ns,IMText *texts,
                 IMAuxDrawCallbackStruct **out)
{
    (void)sid;(void)index;(void)ni;(void)ints;(void)ns;(void)texts;(void)out;
    ++host_get_calls;
    return -1;
}
void host_aux_get_done(uint32_t sid) { (void)sid;assert(!"candidate readback must not enter LE"); }
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n)
{ p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd;(void)req;(void)sid;
    assert(type==W_AUX_REPLY && !captured);
    captured=malloc(n);assert(captured);memcpy(captured,data,n);captured_length=n;++sent;
    return 0;
}
static void write_profile(int directory,const char *value)
{
    int fd=openat(directory,"atokx3.aen",O_WRONLY|O_TRUNC|O_NOFOLLOW);
    assert(fd>=0);
    const char data[]="[入力・変換]\n候補選択キー=";
    assert(write(fd,data,sizeof(data)-1)==(ssize_t)(sizeof(data)-1));
    if(value)assert(write(fd,value,strlen(value))==(ssize_t)strlen(value));
    assert(write(fd,"\n",1)==1);assert(close(fd)==0);
}
static void replace_profile(int directory,const char *contents)
{
    int fd=openat(directory,"atokx3.aen",O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);
    assert(fd>=0);
    assert(write(fd,contents,strlen(contents))==(ssize_t)strlen(contents));
    assert(close(fd)==0);
}
static void request(uint32_t sid,uint32_t ints[5],const char *section,const char *key,
                    int saving,int expect_local,int expected_alphabet,int expect_host)
{
    uint16_t *owned[2]={0};aux_value texts[2];const char *strings[]={section,key};
    for(unsigned i=0;i<2;++i) {
        uint32_t length=0;owned[i]=utf8_to_units(strings[i],&length);assert(owned[i]);
        texts[i]=(aux_value){length,owned[i]};
    }
    unsigned char *data=NULL;size_t length=0;
    assert(!aux_wire_encode(4,ints,5,texts,2,&data,&length));
    wire_message m={W_AUX_GET,81,sid,(uint32_t)length,data};
    unsigned before=host_get_calls, sent_before=sent;
    int rc=aux_get(&m,saving);
    if(expect_local) {
        assert(!rc && host_get_calls==before && sent==sent_before+1 && captured);
        uint32_t index=0,ni=0,ns=0;aux_value *reply=NULL;
        assert(!aux_wire_decode(captured,captured_length,&index,&ni,&reply,&ns));
        assert(index==4 && ni==7 && ns==3);
        assert(wire_u32(captured+12)==7 && wire_u32(captured+16)==3 &&
               wire_u32(captured+20)==0x04300003 &&
               wire_u32(captured+24)==ints[3] && wire_u32(captured+28)==1 &&
               wire_u32(captured+32)==0 && wire_u32(captured+36)==1);
        assert(units_name_eq(&reply[0],"入力・変換") &&
               units_name_eq(&reply[1],"候補選択キー"));
        assert(units_name_eq(&reply[2],expected_alphabet?"英字":"数字"));
        aux_wire_values_free(reply,ns);
    } else {
        assert(!captured);
        assert(host_get_calls==before+(unsigned)(expect_host!=0));
    }
    free(captured);captured=NULL;captured_length=0;
    free(data);for(unsigned i=0;i<2;++i)free(owned[i]);
}
int main(int argc,char **argv)
{
    const int legacy=argc>1&&!strcmp(argv[1],"--legacy");
    char root[]="/tmp/candidate-key-worker-XXXXXX";
    int rootfd=-1;
    if(legacy) {
        rootfd=open_store_root();
        assert(rootfd>=0);
    } else {
        assert(mkdtemp(root) && host_native_store(root)==0);
        rootfd=host_native_store_dup();assert(rootfd>=0);
    }
    assert(!mkdirat(rootfd,"users",0700));
    int users=openat(rootfd,"users",O_RDONLY|O_DIRECTORY);assert(users>=0);
    const char *account=host_account_name();assert(account);
    assert(!mkdirat(users,account,0700));
    int user=openat(users,account,O_RDONLY|O_DIRECTORY);assert(user>=0);
    int fd=openat(user,"atokx3.aen",O_CREAT|O_EXCL|O_WRONLY,0600);assert(fd>=0);close(fd);
    fixture.id=2;gui_role[0]=ROLE_NORMAL;peer=1;request_id=1;
    uint32_t exact[]={5,2,0x04200003,0xfedcba98u,1};
    write_profile(user,"英字");
    request(2,exact,"入力・変換","候補選択キー",0,1,1,0);
    write_profile(user,"数字");
    request(2,exact,"入力・変換","候補選択キー",0,1,0,0);
    write_profile(user,"不明");
    request(2,exact,"入力・変換","候補選択キー",0,1,0,0);
    write_profile(user,NULL);
    request(2,exact,"入力・変換","候補選択キー",0,1,0,0);
    replace_profile(user,"[入力・変換]\n別の設定=英字\n");
    request(2,exact,"入力・変換","候補選択キー",0,1,0,0);
    assert(!unlinkat(user,"atokx3.aen",0));
    request(2,exact,"入力・変換","候補選択キー",0,1,0,0);
    replace_profile(user,"[入力・変換]\n候補選択キー=英字\n");

    /* Exact wire shape and role are the only local route. */
    uint32_t wrong_shape[]={5,2,0x04200003,7,0};
    request(2,wrong_shape,"入力・変換","候補選択キー",0,0,0,0);
    uint32_t wrong_key[]={5,2,0x04200003,7,1};
    request(2,wrong_key,"入力・変換","別の設定",0,0,0,1);
    uint32_t other_query[]={5,2,0x01900001,7,1};
    request(2,other_query,"入力・変換","候補選択キー",0,0,0,1);
    gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    request(2,exact,"入力・変換","候補選択キー",0,0,0,1);
    request(2,other_query,"入力・変換","候補選択キー",0,0,0,1);
    gui_role[0]=ROLE_NORMAL;
    request(2,exact,"入力・変換","候補選択キー",1,0,0,0);

    free(captured);
    assert(!unlinkat(user,"atokx3.aen",0));
    close(user);
    assert(!unlinkat(users,account,AT_REMOVEDIR));
    close(users);
    assert(!unlinkat(rootfd,"users",AT_REMOVEDIR));
    if(!legacy)assert(!unlinkat(rootfd,".connector-lock",0));
    close(rootfd);
    if(!legacy)assert(!rmdir(root));
    puts("candidate key ordinary-role readback PASS");
    return 0;
}
