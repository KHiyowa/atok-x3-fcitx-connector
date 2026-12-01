/* Synthetic profile/replies: no product dictionary or private settings. */
#define _GNU_SOURCE
#define main edict_worker_entry
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

static host_session fixture_session;
static IMAuxDrawCallbackStruct fixture_reply;
static int fixture_ints[7], tamper;
static IMText fixture_texts[1025];
static unsigned char *captured;
static uint32_t captured_length;
static UTFCHAR untouched[]={'u','n','t','o','u','c','h','e','d',0};
static UTFCHAR stale[]={'O','N',',','1',',','s','t','a','l','e','.','d','r','t',',',0};
static int stale_reply;
static const char *expected_flag="ON";
static uint32_t request_token=30;

host_session *host_slot(int slot) { return slot==0 ? &fixture_session : NULL; }
int host_aux_get(uint32_t sid,int index,int ni,const int *ints,int ns,IMText *texts,
                 IMAuxDrawCallbackStruct **out)
{
    assert(sid==2 && index==4 && ni==5 && ns>=2 && ns<=512);
    fixture_ints[0]=7;fixture_ints[1]=2*ns-1;fixture_ints[2]=0x04300003;
    fixture_ints[3]=ints[3]+(tamper==1);fixture_ints[4]=tamper==5?0:1;
    fixture_ints[5]=0;fixture_ints[6]=ns-1-(tamper==4);
    memset(fixture_texts,0,sizeof(fixture_texts));
    fixture_texts[0]=texts[tamper==3?1:0];
    for(int i=1;i<ns;i++) {
        fixture_texts[2*i-1]=texts[tamper==2?0:i];
        fixture_texts[2*i].encoding=UTF16_CODESET;
        if(stale_reply) {
            fixture_texts[2*i].text.utf_chars=stale;
            fixture_texts[2*i].char_length=15;
        }
        if(texts[i].char_length && texts[i].text.utf_chars[0]=='x') {
            fixture_texts[2*i].text.utf_chars=untouched;
            fixture_texts[2*i].char_length=9;
        }
    }
    fixture_reply.count_integer_values=7;fixture_reply.integer_values=fixture_ints;
    fixture_reply.count_string_values=2*ns-1;fixture_reply.string_values=fixture_texts;
    *out=&fixture_reply;return 0;
}
void host_aux_get_done(uint32_t sid) { assert(sid==2); }
uint32_t wire_u32(const unsigned char *p)
{ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
void wire_put(unsigned char *p,uint32_t n)
{ p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n; }
int wire_send(int fd,uint32_t type,uint32_t req,uint32_t sid,const void *data,uint32_t n)
{
    (void)fd;(void)req;assert(type==W_AUX_REPLY && sid==2 && !captured);
    captured=malloc(n);assert(captured);memcpy(captured,data,n);captured_length=n;return 0;
}
static void query(const char *key,const char *basename,int expect_error)
{
    const char *names[]={"辞書引き",key,"x-unrelated"};
    aux_value input[3];uint16_t *owned[3];
    for(unsigned i=0;i<3;i++) {
        uint32_t n=0;owned[i]=utf8_to_units(names[i],&n);assert(owned[i]);
        input[i]=(aux_value){n,owned[i]};
    }
    uint32_t ints[]={5,3,0x04200003,request_token,2};unsigned char *data=NULL;size_t n=0;
    assert(aux_wire_encode(4,ints,5,input,3,&data,&n)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};int rc=aux_get(&m,0);
    if(expect_error)assert(rc<0 && !captured);
    else {
        if(rc||!captured)fprintf(stderr,"readback fixture key=%s token=%u rc=%d captured=%d\n",key,request_token,rc,captured!=NULL);
        assert(rc==0 && captured);uint32_t index,ni,ns;aux_value *values=NULL;
        assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns)==0);
        assert(index==4 && ni==7 && ns==5);
        assert(units_same(&values[0],&input[0]) && units_same(&values[1],&input[1]));
        char *value=utf8_from_units(values[2].units,values[2].length);assert(value);
        if(basename) {
            /* The genuine formatter's final comma is part of the protocol. */
            size_t size=strlen(expected_flag)+strlen(basename)+5;
            char *expected=malloc(size);assert(expected);snprintf(expected,size,"%s,1,%s,",expected_flag,basename);
            if(strcmp(value,expected))fprintf(stderr,"edict Get mismatch key=%s expected=%s actual=%s\n",key,expected,value);
            assert(!strcmp(value,expected));
            free(expected);
        } else assert(!*value);
        char *other=utf8_from_units(values[4].units,values[4].length);
        assert(other && !strcmp(other,"untouched"));
        free(value);free(other);aux_wire_values_free(values,ns);
    }
    free(captured);captured=NULL;free(data);for(unsigned i=0;i<3;i++)free(owned[i]);
}
static void replace_profile(int directory,const char *text)
{
    int fd=openat(directory,"atokx3.aen",O_WRONLY|O_TRUNC|O_NOFOLLOW);assert(fd>=0);
    assert(write(fd,text,strlen(text))==(ssize_t)strlen(text));close(fd);
}
static void bulk_query(int all)
{
    const char *digits[]={"０","１","２","３","４","５","６","７","８","９"};
    aux_value input[62];uint16_t *owned[62];
    for(unsigned i=0;i<62;i++) {
        char key[80];const char *name=i==0?"辞書引き":i==1?"検索":key;
        if(i>=2) {
            unsigned n=(i-2)%30+1;
            snprintf(key,sizeof(key),"%s%s%s",i<32?"日本語辞書":"英語辞書",
                     n>=10?digits[n/10]:"",digits[n%10]);
        }
        uint32_t n=0;owned[i]=utf8_to_units(name,&n);assert(owned[i]);input[i]=(aux_value){n,owned[i]};
    }
    uint32_t ints[]={5,62,0x04200003,16,61};unsigned char *data=NULL;size_t n=0;
    assert(aux_wire_encode(4,ints,5,input,62,&data,&n)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};assert(aux_get(&m,0)==0 && captured);
    uint32_t index,ni,ns;aux_value *values=NULL;
    assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns)==0);
    assert(index==4 && ni==7 && ns==123 && units_same(&values[0],&input[0]));
    for(unsigned i=1;i<62;i++) {
        assert(units_same(&values[2*i-1],&input[i]));
        char *value=utf8_from_units(values[2*i].units,values[2*i].length);assert(value);
        const char *base=all&&i>=2?"j_ekimei.drt":i==2||i==61?"j_ekimei.drt":i==3?"atokki.drt":NULL;
        if(base) { char expected[256];snprintf(expected,sizeof(expected),"ON,1,%s,",base);assert(!strcmp(value,expected)); }
        else assert(!*value);
        free(value);
    }
    aux_wire_values_free(values,ns);free(captured);captured=NULL;free(data);
    for(unsigned i=0;i<62;i++)free(owned[i]);
}
static void many_registered_dictionaries(int directory)
{
    const char *digits[]={"０","１","２","３","４","５","６","７","８","９"};
    char profile[32768]="[辞書引き]\n";size_t used=strlen(profile);
    aux_value input[101];uint16_t *owned[101];
    uint32_t units=0;owned[0]=utf8_to_units("辞書引き",&units);assert(owned[0]);input[0]=(aux_value){units,owned[0]};
    for(unsigned i=1;i<=100;++i) {
        char key[96]="日本語辞書",number[16];snprintf(number,sizeof(number),"%u",i);
        for(const char *p=number;*p;++p)strcat(key,digits[*p-'0']);
        used+=(size_t)snprintf(profile+used,sizeof(profile)-used,"%s=ON,1,Fixture Edition-%u.DRT\n",key,i);
        assert(used<sizeof(profile));owned[i]=utf8_to_units(key,&units);assert(owned[i]);input[i]=(aux_value){units,owned[i]};
    }
    replace_profile(directory,profile);
    uint32_t ints[]={5,101,0x04200003,7,100};unsigned char *data=NULL;size_t n=0;
    assert(aux_wire_encode(4,ints,5,input,101,&data,&n)==0);
    wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};assert(aux_get(&m,0)==0&&captured);
    uint32_t index,ni,ns;aux_value *values=NULL;assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns)==0);
    assert(index==4&&ni==7&&ns==201);
    for(unsigned i=1;i<=100;++i) {
        char expected[128];snprintf(expected,sizeof(expected),"ON,1,Fixture Edition-%u.DRT,",i);
        char *value=utf8_from_units(values[2*i].units,values[2*i].length);assert(value&&!strcmp(value,expected));free(value);
    }
    aux_wire_values_free(values,ns);free(captured);captured=NULL;free(data);
    for(unsigned i=0;i<=100;++i)free(owned[i]);
}
static void generic_dictionary_set_read(void)
{
    const char *names[]={"辞書セット１","辞書セット名称","x-unrelated"};
    aux_value input[3];uint16_t *owned[3];
    for(unsigned i=0;i<3;++i) { uint32_t n=0;owned[i]=utf8_to_units(names[i],&n);assert(owned[i]);input[i]=(aux_value){n,owned[i]}; }
    const uint32_t tokens[]={0,5,7,30,0xffffffffu};
    for(size_t i=0;i<sizeof(tokens)/sizeof(tokens[0]);++i) {
        // A late recognized key must not leak when earlier keys pass through.
        if(i) { aux_value swap=input[1];input[1]=input[2];input[2]=swap; }
        uint32_t ints[]={5,3,0x04200003,tokens[i],2};unsigned char *data=NULL;size_t n=0;
        assert(aux_wire_encode(4,ints,5,input,3,&data,&n)==0);
        wire_message m={W_AUX_GET,1,2,(uint32_t)n,data};assert(aux_get(&m,0)==0&&captured);
        uint32_t index,ni,ns;aux_value *values=NULL;assert(aux_wire_decode(captured,captured_length,&index,&ni,&values,&ns)==0);
        assert(ni==7&&ns==5);
        unsigned name_index=units_name_eq(&input[1],"辞書セット名称")?2:4;
        char *name=utf8_from_units(values[name_index].units,values[name_index].length);assert(name&&!strcmp(name,"Generic set"));free(name);
        unsigned unknown_index=name_index==2?4:2;
        char *unknown=utf8_from_units(values[unknown_index].units,values[unknown_index].length);assert(unknown&&!strcmp(unknown,"untouched"));free(unknown);
        aux_wire_values_free(values,ns);free(captured);captured=NULL;free(data);
    }
    for(unsigned i=0;i<3;++i)free(owned[i]);
}
int main(void)
{
    char native[]="/tmp/edict-worker-XXXXXX";assert(mkdtemp(native));
    assert(host_native_store(native)==0);
    fixture_session.id=2;gui_role[0]=ROLE_NATIVE_PROPERTYAUX;native_gui_enabled=1;
    peer=1;request_id=1;
    int root=host_native_store_dup();assert(root>=0);assert(mkdirat(root,"users",0700)==0);
    int users=openat(root,"users",O_RDONLY|O_DIRECTORY);assert(users>=0);
    const char *account=host_account_name();assert(account);assert(mkdirat(users,account,0700)==0);
    int user=openat(users,account,O_RDONLY|O_DIRECTORY);assert(user>=0);
    int fd=openat(user,"atokx3.aen",O_CREAT|O_EXCL|O_WRONLY,0600);assert(fd>=0);close(fd);
    replace_profile(user,"[辞書引き]\n日本語辞書１=ON,1,j_ekimei.drt\n日本語辞書２=ON,1,atokki.drt\n英語辞書３０=ON,1,j_ekimei.drt\n");
    query("日本語辞書１","j_ekimei.drt",0);
    query("日本語辞書２","atokki.drt",0);
    query("英語辞書３０","j_ekimei.drt",0);
    const uint32_t tokens[]={0,1,5,6,14,16,127,0xffffffffu};
    for(size_t i=0;i<sizeof(tokens)/sizeof(tokens[0]);++i) {
        request_token=tokens[i];query("日本語辞書１","j_ekimei.drt",0);
    }
    request_token=30;
    bulk_query(0);
    const char *digits[]={"０","１","２","３","４","５","６","７","８","９"};
    char complete[8192];size_t used=(size_t)snprintf(complete,sizeof(complete),"[辞書引き]\n");
    for(unsigned i=0;i<60;i++) {
        unsigned n=i%30+1;
        int wrote=snprintf(complete+used,sizeof(complete)-used,"%s%s%s=ON,1,j_ekimei.drt\n",
            i<30?"日本語辞書":"英語辞書",n>=10?digits[n/10]:"",digits[n%10]);
        assert(wrote>0 && (size_t)wrote<sizeof(complete)-used);used+=(size_t)wrote;
    }
    replace_profile(user,complete);bulk_query(1);query("日本語辞書１０","j_ekimei.drt",0);
    /* Canonical decimal fullwidth names only; no slot zero, 31 or aliases. */
    query("日本語辞書０",NULL,0);query("日本語辞書３１",NULL,0);
    query("日本語辞書1",NULL,0);query("日本語辞書０１",NULL,0);
    gui_role[0]=ROLE_NORMAL;query("日本語辞書１",NULL,0);gui_role[0]=ROLE_NATIVE_PROPERTYAUX;
    for(tamper=1;tamper<=5;tamper++)query("日本語辞書１",NULL,1);
    tamper=0;
    assert(fchmodat(user,"atokx3.aen",0644,0)==0);query("日本語辞書１",NULL,1);
    assert(fchmodat(user,"atokx3.aen",0600,0)==0);
    replace_profile(user,"[辞書引き]\n日本語辞書１=ON,1,atokki.drt\n");
    stale_reply=1;
    query("日本語辞書１","atokki.drt",0);
    replace_profile(user,"[辞書引き]\n日本語辞書１=OFF,1,atokki.drt\n");
    expected_flag="OFF";query("日本語辞書１","atokki.drt",0);expected_flag="ON";
    replace_profile(user,"[辞書引き]\n日本語辞書１=\n");query("日本語辞書１",NULL,0);
    stale_reply=0;
    replace_profile(user,"[辞書引き]\n検索=する\n");query("日本語辞書１",NULL,0);
    const char *names[]={"OtherVendor.DRT","Mixed Edition.DrT","日本語の辞典.DRT",
        "registered.data","../relative-asset.drt","/fixtures/shared dictionaries/日本語.DRT",
        "filename\\with-backslash.DRT"};
    for(size_t i=0;i<sizeof(names)/sizeof(names[0]);++i) {
        char profile[1024];snprintf(profile,sizeof(profile),"[辞書引き]\n日本語辞書１=ON,1,%s\n",names[i]);
        replace_profile(user,profile);query("日本語辞書１",names[i],0);
    }
    char long_name[601];memset(long_name,'x',600);long_name[600]=0;
    char long_profile[1024];snprintf(long_profile,sizeof(long_profile),"[辞書引き]\n日本語辞書１=ON,1,%s\n",long_name);
    replace_profile(user,long_profile);query("日本語辞書１",long_name,0);
    many_registered_dictionaries(user);
    replace_profile(user,"[辞書セット１]\n辞書セット名称=Generic set\n");
    generic_dictionary_set_read();
    // Readback is not a filesystem write-target authorization. Only malformed
    // value grammar remains invalid; write-capability tests stay separate.
    const char *invalid[]={"ON,1,atokki.drt,extra","BROKEN,1,fixture.DRT","ON,2,fixture.DRT"};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++) {
        char profile[256];snprintf(profile,sizeof(profile),"[辞書引き]\n日本語辞書１=%s\n",invalid[i]);
        replace_profile(user,profile);query("日本語辞書１",NULL,1);
    }
    close(user);close(users);close(root);
    puts("PASS electronic dictionary readback: live data, role, correlation and file protections");
    return 0;
}
