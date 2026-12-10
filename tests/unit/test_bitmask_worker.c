/* Synthetic replies and a private synthetic profile, never product assets. */
#define _GNU_SOURCE
#define main bitmask_worker_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
int host_ensure_detail(uint32_t sid,uint32_t ordinal){(void)sid;(void)ordinal;return -1;}
#include <assert.h>

static host_session fixture_session;
static IMAuxDrawCallbackStruct fixture_reply;
static int fixture_ints[7], tamper;
static int kigo_test;
static IMText fixture_texts[213];
static UTFCHAR *fixture_units[213];
static unsigned char *captured;
static uint32_t captured_length;

host_session *host_slot(int slot) { return slot==0 ? &fixture_session : NULL; }
int host_aux_get(uint32_t sid,int index,int ni,const int *ints,int ns,IMText *texts,
                 IMAuxDrawCallbackStruct **out)
{
    assert(sid==2 && index==4 && ni==5 && (ns==4 || ns==107));
    fixture_ints[0]=7; fixture_ints[1]=2*ns-1; fixture_ints[2]=0x04300003;
    fixture_ints[3]=ints[3]+(tamper==1); fixture_ints[4]=1; fixture_ints[5]=0; fixture_ints[6]=ns-1;
    fixture_texts[0]=texts[0]; fixture_texts[1]=texts[1]; fixture_texts[3]=texts[2]; fixture_texts[5]=texts[3];
    if(kigo_test&&ns==4) {
        IMText actual=fixture_texts[2];
        fixture_texts[2]=actual;fixture_texts[4]=actual;fixture_texts[6]=actual;
    }
    if(tamper==2) fixture_texts[1]=texts[2];
    if(tamper==3) fixture_texts[5]=texts[1];
    if(tamper==4) fixture_texts[0]=texts[2];
    if(tamper==5) fixture_ints[6]=2;
    if(tamper==6) fixture_ints[4]=0;
    if(ns==107){
        for(int i=0;i<106;i++){
            fixture_texts[2*i+1]=texts[i+1];
            if(i<3)continue;
            fixture_texts[2*i+2]=fixture_texts[6];
            if(i==3){fixture_texts[8].text.utf_chars=fixture_units[8];fixture_texts[8].char_length=5;}
        }
    }
    fixture_reply.count_integer_values=7; fixture_reply.integer_values=fixture_ints;
    fixture_reply.count_string_values=2*ns-1; fixture_reply.string_values=fixture_texts;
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

static void text(unsigned i,const char *s)
{
    free(fixture_units[i]);fixture_units[i]=NULL;
    uint32_t n=0;
    if(*s){fixture_units[i]=utf8_to_units(s,&n);assert(fixture_units[i]);}
    fixture_texts[i]=(IMText){.encoding=UTF16_CODESET,.char_length=n};
    fixture_texts[i].text.utf_chars=fixture_units[i];
}
static void replace_fixture(int directory,const char *content)
{
    int fd=openat(directory,"atokx3.aen",O_WRONLY|O_TRUNC|O_NOFOLLOW);assert(fd>=0);
    size_t n=strlen(content);assert(write(fd,content,n)==(ssize_t)n);close(fd);
}
static int query(const char *expected)
{
    const char *names[]={"入力・変換","句読点モード","漢字入力モード","connector-readback-unknown"};
    aux_value input[4]; uint16_t *owned[4];
    for(unsigned i=0;i<4;i++){uint32_t n=0;owned[i]=utf8_to_units(names[i],&n);assert(owned[i]);input[i]=(aux_value){n,owned[i]};}
    uint32_t ints[]={5,4,0x04200003,30,3}; unsigned char *data=NULL; size_t n=0;
    assert(aux_wire_encode(4,ints,5,input,4,&data,&n)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};
    int rc=aux_get(&m,0);
    if(expected){
        assert(rc==0 && captured);
        uint32_t index,ni,ns; aux_value *values=NULL;
        assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns)==0);
        assert(index==4 && ni==7 && ns==7);
        for(unsigned i=0;i<7;i++)assert(wire_u32(captured+12+4*i)==(uint32_t)fixture_ints[i]);
        char *mask=utf8_from_units(values[2].units,values[2].length);
        assert(mask && !strcmp(mask,expected)); free(mask);
        char *scalar=utf8_from_units(values[4].units,values[4].length);
        char *unknown=utf8_from_units(values[6].units,values[6].length);
        assert(scalar && !strcmp(scalar,"Ｒ漢")); assert(unknown && !strcmp(unknown,"untouched"));
        free(scalar);free(unknown);aux_wire_values_free(values,ns);
    } else assert(rc<0 && !captured);
    free(captured);captured=NULL;free(data);for(unsigned i=0;i<4;i++)free(owned[i]);
    return rc;
}
static void wide_query(void)
{
    aux_value input[107]; uint16_t *owned[107];
    const char *names[]={"入力・変換","句読点モード","漢字入力モード",
                         "connector-readback-unknown","スペースキー全角入力"};
    for(unsigned i=0;i<107;i++){
        char name[64];snprintf(name,sizeof(name),"connector-unknown-%u",i);
        uint32_t n=0;owned[i]=utf8_to_units(i<5?names[i]:name,&n);assert(owned[i]);
        input[i]=(aux_value){n,owned[i]};
    }
    uint32_t ints[]={5,107,0x04200003,1,106};unsigned char *data=NULL;size_t n=0;
    assert(aux_wire_encode(4,ints,5,input,107,&data,&n)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};assert(aux_get(&m,0)==0 && captured);
    uint32_t index,ni,ns;aux_value *values=NULL;
    assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns)==0);
    assert(index==4 && ni==7 && ns==213);
    assert(wire_u32(captured+24)==1 && wire_u32(captured+36)==106);
    assert(values[0].length==input[0].length && !memcmp(values[0].units,input[0].units,2*input[0].length));
    for(unsigned i=0;i<106;i++){
        assert(values[2*i+1].length==input[i+1].length);
        assert(!memcmp(values[2*i+1].units,input[i+1].units,2*input[i+1].length));
        char *value=utf8_from_units(values[2*i+2].units,values[2*i+2].length);assert(value);
        assert(!strcmp(value,i==0?"0111":i==1?"Ｒ漢":i==3?"00000":"untouched"));free(value);
    }
    aux_wire_values_free(values,ns);free(captured);captured=NULL;
    free(data);for(unsigned i=0;i<107;i++)free(owned[i]);
}
static void kigo_query(const char *expected[3])
{
    const char *names[]={"入力・変換","半角記号指定文字","全角記号指定文字","学習記号指定文字"};
    aux_value input[4];uint16_t *owned[4];
    for(unsigned i=0;i<4;i++){uint32_t n=0;owned[i]=utf8_to_units(names[i],&n);assert(owned[i]);input[i]=(aux_value){n,owned[i]};}
    uint32_t ints[]={5,4,0x04200003,31,3};unsigned char *data=NULL;size_t n=0;
    assert(aux_wire_encode(4,ints,5,input,4,&data,&n)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};kigo_test=1;
    int rc=aux_get(&m,0);
    if(!expected) {
        assert(rc<0&&!captured);
        free(data);for(unsigned i=0;i<4;i++)free(owned[i]);kigo_test=0;return;
    }
    assert(rc==0&&captured);
    uint32_t index,ni,ns;aux_value *values=NULL;
    assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns)==0&&ns==7);
    for(unsigned i=0;i<3;i++) {
        char *value=utf8_from_units(values[2*i+2].units,values[2*i+2].length);assert(value);
        assert(!strcmp(value,expected[i]));free(value);
    }
    aux_wire_values_free(values,ns);free(captured);captured=NULL;free(data);
    for(unsigned i=0;i<4;i++)free(owned[i]);
    kigo_test=0;
}

int main(void)
{
    char native[]="/tmp/bitmask-worker-XXXXXX";assert(mkdtemp(native));
    assert(host_native_store(native)==0);
    fixture_session.id=2; gui_role[0]=ROLE_NATIVE_PROPERTYAUX; native_gui_enabled=1;
    peer=1; request_id=1;
    int root=host_native_store_dup();assert(root>=0);assert(mkdirat(root,"users",0700)==0);
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY);assert(users>=0);
    const char *account=host_account_name();assert(account);assert(mkdirat(users,account,0700)==0);
    int user=openat(users,account,O_RDONLY|O_DIRECTORY);assert(user>=0);
    int file=openat(user,"atokx3.aen",O_CREAT|O_EXCL|O_WRONLY,0600);assert(file>=0);
    const char profile[]="[入力・変換]\n句読点モード=0111\nスペースキー全角入力=00000\n半角記号指定文字=\"!?\"\n全角記号指定文字=\"｡､･｢｣\"\n学習記号指定文字=\"!\"#$%&\\~\"\n";
    assert(write(file,profile,sizeof(profile)-1)==(ssize_t)(sizeof(profile)-1));close(file);
    text(2,"1111");text(4,"Ｒ漢");text(6,"untouched");text(8,"11111");
    query("0111");
    text(2,"");kigo_query((const char *[]){"\"!?\"","\"｡､･｢｣\"","\"!\"#$%&\\~\""});
    tamper=1;kigo_query(NULL); /* mismatched response token */
    tamper=2;kigo_query(NULL); /* mismatched response key */
    tamper=0;
    text(2,"actual");kigo_query((const char *[]){"actual","actual","actual"});text(2,"");
    gui_role[0]=ROLE_NORMAL;kigo_query((const char *[]){"","",""});gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    replace_fixture(user,"[入力・変換]\n");
    kigo_query((const char *[]){"","",""});
    replace_fixture(user,"[入力・変換]\n半角記号指定文字=!? \n");
    kigo_query(NULL); /* malformed/unquoted saved target must fail closed */
    replace_fixture(user,profile);
    text(2,"1111");
    text(4,"Ｒ漢");text(6,"untouched");text(8,"11111");
    wide_query();
    /* Normal input roles may not inherit the profile-backed GUI adapter. */
    gui_role[0]=ROLE_NORMAL;query("1111");gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    for(tamper=1;tamper<=6;tamper++)query(NULL);
    tamper=0;
    /* A response adapter must not bypass existing anchored-file protections. */
    assert(fchmodat(user,"atokx3.aen",0644,0)==0);query(NULL);
    gui_role[0]=ROLE_NORMAL;query("1111");gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    assert(fchmodat(user,"atokx3.aen",0600,0)==0);query("0111");
    replace_fixture(user,"[入力・変換]\n句読点モード=1112\n");query(NULL);
    replace_fixture(user,"[入力・変換]\n句読点モード=1011\n");query("1011");
    replace_fixture(user,"[入力・変換]\n漢字入力モード=Ｒ漢\n");query("1111");
    close(user);close(users);close(root);
    for(unsigned i=0;i<213;i++)free(fixture_units[i]);
    puts("PASS bitmask worker: bulk correlation, role isolation, anchored profile checks");
    return 0;
}
