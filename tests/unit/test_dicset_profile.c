/* Synthetic INI data only: no product profile or dictionary names. */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/ipc/dicset_profile.h"

/* User-dictionary helper: 0=profile value, 1=unchanged, -1=unsafe profile.
 * Lookup allowlists for the old callers must remain unchanged. */

static void rejects(const char *data, size_t bytes)
{
    dicset_profile *profile=dicset_profile_parse(data,bytes);
    assert(!profile);
}

#define REJECT(s) rejects(s,sizeof(s)-1)

static void abbrev_profile_value(const char *saved_value,int expected)
{
    char data[2048];
    int n=snprintf(data,sizeof(data),"[省入力データ]\nシステムデータ１=%s\n",saved_value);
    assert(n>0&&(size_t)n<sizeof(data));
    dicset_profile *profile=dicset_profile_parse(data,(size_t)n);assert(profile);
    struct dicset_abbrev_fields fields={0};
    int result=dicset_profile_abbrev_value(profile,"省入力データ","システムデータ１",&fields);
    assert(result==expected);
    if(expected==0&&*saved_value) {
        assert(fields.flag_length==2&&!memcmp(fields.flag,"ON",2));
        assert(fields.basename_length==strlen("/資料 名.dar"));
        assert(!memcmp(fields.basename,"/資料 名.dar",fields.basename_length));
    }
    dicset_profile_free(profile);
}

static void abbrev_profile_label(const char *saved_value,const char *expected_label)
{
    char data[2048];
    int n=snprintf(data,sizeof(data),"[省入力データ]\nシステムデータ１=%s\n",saved_value);
    assert(n>0&&(size_t)n<sizeof(data));
    dicset_profile *profile=dicset_profile_parse(data,(size_t)n);assert(profile);
    struct dicset_abbrev_fields fields={0};
    assert(dicset_profile_abbrev_value(profile,"省入力データ","システムデータ１",&fields)==0);
    assert(fields.failure==DICSET_ABBREV_OK);
    assert(fields.label_length==strlen(expected_label));
    assert(!fields.label_length||!memcmp(fields.label,expected_label,fields.label_length));
    dicset_profile_free(profile);
}

static void abbrev_profile_reject(const char *saved_value,enum dicset_abbrev_failure failure)
{
    char data[2048];
    int n=snprintf(data,sizeof(data),"[省入力データ]\nシステムデータ１=%s\n",saved_value);
    assert(n>0&&(size_t)n<sizeof(data));
    dicset_profile *profile=dicset_profile_parse(data,(size_t)n);assert(profile);
    struct dicset_abbrev_fields fields={0};
    assert(dicset_profile_abbrev_value(profile,"省入力データ","システムデータ１",&fields)==-1);
    assert(fields.failure==failure);
    dicset_profile_free(profile);
}

static void abbrev_profile_tests(void)
{
    /* Diagnostic metadata must describe rejection without changing the old
     * -1 contract or retaining a prior failure on the next valid read. */
    const struct { const char *value; enum dicset_abbrev_failure failure; unsigned fields; } cases[]={
        {"ON,1",DICSET_ABBREV_FIELDCOUNT,2},
        {"ON,1,name,label,extra",DICSET_ABBREV_FIELDCOUNT,5},
        {"ON,1,name,label,a,b,c,d",DICSET_ABBREV_FIELDCOUNT,5},
        {"on,1,name,label",DICSET_ABBREV_FLAG,4},
        {"ON,2,name,label",DICSET_ABBREV_TYPE,4},
        {"OFF,1,,",DICSET_ABBREV_BASENAME_EMPTY,4},
        {"ON,1,tab\tname,label",DICSET_ABBREV_CONTROL,4},
        {"ON,1,name,tab\tlabel",DICSET_ABBREV_CONTROL,4},
        {"ON,1,name,del\177label",DICSET_ABBREV_CONTROL,4},
        {"on,1,name",DICSET_ABBREV_FLAG,3},
        {"ON,2,name",DICSET_ABBREV_TYPE,3},
        {"ON,1,",DICSET_ABBREV_BASENAME_EMPTY,3},
        {"ON,1,tab\tname",DICSET_ABBREV_CONTROL,3},
    };
    for(size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        char data[2048];int bytes=snprintf(data,sizeof(data),
            "[省入力データ]\nシステムデータ１=%s\nシステムデータ２=OFF,1,valid.dar,有効な表示名\nシステムデータ３=\n",cases[i].value);
        assert(bytes>0&&(size_t)bytes<sizeof(data));
        dicset_profile *p=dicset_profile_parse(data,(size_t)bytes);assert(p);
        struct dicset_abbrev_fields f={0};
        assert(dicset_profile_abbrev_value(p,"省入力データ","システムデータ１",&f)==-1);
        assert(f.failure==cases[i].failure);
        assert(f.field_count==cases[i].fields); /* capped at five */
        assert(dicset_profile_abbrev_value(p,"省入力データ","システムデータ２",&f)==0);
        assert(f.failure==DICSET_ABBREV_OK);
        assert(f.field_count==4);
        assert(dicset_profile_abbrev_value(p,"省入力データ","システムデータ１",&f)==-1);
        assert(dicset_profile_abbrev_value(p,"省入力データ","システムデータ３",&f)==0);
        assert(f.failure==DICSET_ABBREV_OK);
        assert(f.field_count==0);
        assert(dicset_profile_abbrev_value(p,"省入力データ","システムデータ４",&f)==1);
        assert(f.failure==DICSET_ABBREV_OK);
        assert(f.field_count==0);
        dicset_profile_free(p);
    }
    const char *digits[]={"０","１","２","３","４","５","６","７","８","９"};
    char key[64];
    for(unsigned n=1;n<=30;++n) {
        snprintf(key,sizeof(key),"システムデータ%s%s",n>=10?digits[n/10]:"",digits[n%10]);
        assert(dicset_profile_abbrev_key(key));
    }
    const char *aliases[]={"システムデータ０","システムデータ３１","システムデータ1",
        "システムデータ０１","システムデータ００","システムデータ３００","他システムデータ１"};
    for(size_t i=0;i<sizeof(aliases)/sizeof(aliases[0]);++i)
        assert(!dicset_profile_abbrev_key(aliases[i]));

    abbrev_profile_value("ON,1,/資料 名.dar,",0); /* opaque basename; empty label */
    char base231[234];memset(base231,'b',231);base231[231]=0;
    char value231[512];snprintf(value231,sizeof(value231),"ON,1,%s,",base231);
    abbrev_profile_label(value231,"");
    size_t base_length=0;
    assert(dicset_profile_abbrev_basename_length(value231,&base_length)==0&&base_length==231);
    base231[231]='b';base231[232]=0;
    snprintf(value231,sizeof(value231),"ON,1,%s,",base231);
    assert(dicset_profile_abbrev_basename_length(value231,&base_length)==0&&base_length==232);
    abbrev_profile_reject(value231,DICSET_ABBREV_BASENAME_LENGTH);
    char jp_base[235];
    for(unsigned i=0;i<77;++i)memcpy(jp_base+3*i,"\xe3\x81\x82",3);
    jp_base[231]=0;
    snprintf(value231,sizeof(value231),"ON,1,%s,",jp_base);
    abbrev_profile_label(value231,""); /* 77 three-byte characters = 231 bytes */
    for(unsigned i=0;i<77;++i)memcpy(jp_base+3*i,"\xe3\x81\x82",3);
    jp_base[231]='x';jp_base[232]=0; /* exactly 232 UTF-8 bytes */
    snprintf(value231,sizeof(value231),"ON,1,%s,",jp_base);
    abbrev_profile_reject(value231,DICSET_ABBREV_BASENAME_LENGTH);
    {
        char unsafe_value[260] = "ON,1,";
        memset(unsafe_value + 5, 'x', 232);
        unsafe_value[237] = '\0';
        abbrev_profile_value(unsafe_value, -1); /* LE path buffer overflows at 232 bytes */
    }
    abbrev_profile_value("ON,1,/資料 名.dar",0); /* saved label omitted */
    abbrev_profile_label("ON,1,atokkh.dar,慣用表現データ","慣用表現データ");
    abbrev_profile_label("ON,1,atokkh.dar",""); /* three fields: no label */
    abbrev_profile_label("ON,1,atokkh.dar,",""); /* trailing comma: empty label */
    /* The display-name bound is bytes. 255 UTF-8 bytes is accepted, 256 is a
     * fixed fail-closed rejection rather than a partial or truncated label. */
    char long_label[257];
    memset(long_label,'a',255);long_label[255]=0;
    char long_value[1024];
    int n=snprintf(long_value,sizeof(long_value),"ON,1,long.dar,%s",long_label);
    assert(n>0&&(size_t)n<sizeof(long_value));
    abbrev_profile_label(long_value,long_label);
    memset(base231,'b',231);base231[231]=0;
    n=snprintf(long_value,sizeof(long_value),"ON,1,%s,%s",base231,long_label);
    assert(n>0&&(size_t)n<sizeof(long_value));
    abbrev_profile_label(long_value,long_label); /* 231 + 255 = 486 <= 505 */
    memset(long_label,'a',256);long_label[256]=0;
    n=snprintf(long_value,sizeof(long_value),"ON,1,long.dar,%s",long_label);
    assert(n>0&&(size_t)n<sizeof(long_value));
    char long_data[1024];
    n=snprintf(long_data,sizeof(long_data),"[省入力データ]\nシステムデータ１=%s\n",long_value);
    assert(n>0&&(size_t)n<sizeof(long_data));
    dicset_profile *long_profile=dicset_profile_parse(long_data,(size_t)n);assert(long_profile);
    struct dicset_abbrev_fields long_fields={0};
    assert(dicset_profile_abbrev_value(long_profile,"省入力データ","システムデータ１",&long_fields)==-1);
    assert(long_fields.failure==DICSET_ABBREV_LABEL_LENGTH&&long_fields.field_count==4);
    dicset_profile_free(long_profile);
    /* The path-safety bound applies even when the combined Save text would
     * otherwise fit the 505-byte intermediate allowance. */
    char combined[600];
    memset(combined,'b',250);combined[250]=0;
    memset(long_label,'l',255);long_label[255]=0;
    n=snprintf(long_value,sizeof(long_value),"ON,1,%s,%s",combined,long_label);
    assert(n>0&&(size_t)n<sizeof(long_value));
    abbrev_profile_reject(long_value,DICSET_ABBREV_BASENAME_LENGTH); /* combined 505 */
    combined[250]='b';combined[251]=0; /* 251 + 255 == 506 */
    n=snprintf(long_value,sizeof(long_value),"ON,1,%s,%s",combined,long_label);
    assert(n>0&&(size_t)n<sizeof(long_value));
    abbrev_profile_reject(long_value,DICSET_ABBREV_BASENAME_LENGTH);
    /* Empty labels do not bypass the 231-byte path-safety limit. */
    memset(combined,'b',250);combined[250]=0;
    n=snprintf(long_value,sizeof(long_value),"ON,1,%s,",combined);
    assert(n>0&&(size_t)n<sizeof(long_value));
    abbrev_profile_reject(long_value,DICSET_ABBREV_BASENAME_LENGTH);
    /* The old combined-505 boundary remains below its separate ceiling, but
     * the stronger LE path bound rejects this 250-byte basename. */
    assert(dicset_profile_scan_abbrev("[省入力データ]\nシステムデータ１=ON,1,",
        strlen("[省入力データ]\nシステムデータ１=ON,1,"),231)==0);
    char raw_store[1024];
    n=snprintf(raw_store,sizeof(raw_store),"[other]\nx=ON,1,%s\n[省入力データ]\nシステムデータ１=ON,1,%s,\n",combined,combined);
    assert(n>0&&(size_t)n<sizeof(raw_store));
    assert(dicset_profile_scan_abbrev(raw_store,(size_t)n,231)==1);
    assert(dicset_profile_scan_abbrev("[省入力データ]\nシステムデータ１=ON,1,実用名.dar,\n",
        strlen("[省入力データ]\nシステムデータ１=ON,1,実用名.dar,\n"),231)==0);
    const char malformed_prefix[]="[Other]\nvalue=\xff\n[省入力データ]\nシステムデータ１=ON,1,";
    const char malformed_suffix[]=",\n";
    char malformed_with_danger[512];size_t malformed_size=sizeof(malformed_prefix)-1;
    memcpy(malformed_with_danger,malformed_prefix,malformed_size);
    memset(malformed_with_danger+malformed_size,'x',232);malformed_size+=232;
    memcpy(malformed_with_danger+malformed_size,malformed_suffix,sizeof(malformed_suffix)-1);
    malformed_size+=sizeof(malformed_suffix)-1;
    assert(dicset_profile_scan_abbrev(malformed_with_danger,malformed_size,231)==1);
    const char malformed_without_danger[]="[Other]\nvalue=\xff\n[省入力データ]\n"
        "システムデータ１=ON,1,short.dar,\n";
    assert(dicset_profile_scan_abbrev(malformed_without_danger,sizeof(malformed_without_danger)-1,231)==0);
    assert(dicset_profile_scan_abbrev("[Other]\nシステムデータ１=ON,1,long,\n",
        strlen("[Other]\nシステムデータ１=ON,1,long,\n"),0)==0);
    /* The bound counts UTF-8 bytes, not characters: 85 three-byte characters
     * fit exactly, 86 characters exceed the same bound. */
    char jp_label[259];
    for(unsigned i=0;i<85;++i)memcpy(jp_label+3*i,"\xe3\x81\x82",3);
    jp_label[255]=0;
    n=snprintf(long_value,sizeof(long_value),"ON,1,long.dar,%s",jp_label);
    assert(n>0&&(size_t)n<sizeof(long_value));
    abbrev_profile_label(long_value,jp_label);
    for(unsigned i=0;i<86;++i)memcpy(jp_label+3*i,"\xe3\x81\x82",3);
    jp_label[258]=0;
    n=snprintf(long_value,sizeof(long_value),"ON,1,long.dar,%s",jp_label);
    assert(n>0&&(size_t)n<sizeof(long_value));
    n=snprintf(long_data,sizeof(long_data),"[省入力データ]\nシステムデータ１=%s\n",long_value);
    assert(n>0&&(size_t)n<sizeof(long_data));
    long_profile=dicset_profile_parse(long_data,(size_t)n);assert(long_profile);
    assert(dicset_profile_abbrev_value(long_profile,"省入力データ","システムデータ１",&long_fields)==-1);
    assert(long_fields.failure==DICSET_ABBREV_LABEL_LENGTH&&long_fields.field_count==4);
    dicset_profile_free(long_profile);
    const char short_off[]="[省入力データ]\nシステムデータ１=OFF,1,Second Fixture.DAR\n";
    dicset_profile *short_profile=dicset_profile_parse(short_off,sizeof(short_off)-1);assert(short_profile);
    struct dicset_abbrev_fields short_fields={0};
    assert(dicset_profile_abbrev_value(short_profile,"省入力データ","システムデータ１",&short_fields)==0);
    assert(short_fields.failure==DICSET_ABBREV_OK&&short_fields.field_count==3);
    assert(short_fields.flag_length==3&&!memcmp(short_fields.flag,"OFF",3));
    assert(short_fields.basename_length==strlen("Second Fixture.DAR"));
    assert(short_fields.label_length==0);
    dicset_profile_free(short_profile);
    abbrev_profile_value("",0); /* explicit empty */
    const char *bad[]={"ON,1,name,label,extra","BROKEN,1,name,label","ON,2,name,label",
        "ON,1","ON,1,,label","ON,1,name,tab\tlabel",
        "ON,1,name,control\001label"};
    for(size_t i=0;i<sizeof(bad)/sizeof(bad[0]);++i)abbrev_profile_value(bad[i],-1);
    /* Invalid UTF-8 is rejected by the profile grammar before any label is
     * exposed; an over-long label is rejected by the value parser above. */
    REJECT("[省入力データ]\nシステムデータ１=ON,1,base.dar,\xff\n");

    dicset_profile *profile=dicset_profile_parse("[省入力データ]\nシステムデータ２=OFF,1,keep.dar,label\n",
        strlen("[省入力データ]\nシステムデータ２=OFF,1,keep.dar,label\n"));assert(profile);
    struct dicset_abbrev_fields fields={0};
    assert(dicset_profile_abbrev_value(profile,"省入力データ","システムデータ１",&fields)==1);
    assert(dicset_profile_abbrev_value(profile,"Other","システムデータ２",&fields)==1);
    dicset_profile_free(profile);
}

static void candidate_key_profile_tests(void)
{
    const char *ascii=
        "[入力・変換]\n候補選択キー=英字\n"
        "[other]\n候補選択キー=数字\n";
    dicset_profile *p=dicset_profile_parse(ascii,strlen(ascii));assert(p);
    assert(dicset_profile_candidate_key_alphabet(p)==1);
    dicset_profile_free(p);
    const char *numeric="[入力・変換]\n候補選択キー=数字\n";
    p=dicset_profile_parse(numeric,strlen(numeric));assert(p);
    assert(dicset_profile_candidate_key_alphabet(p)==0);
    dicset_profile_free(p);
    const char *missing="[入力・変換]\nother=英字\n";
    p=dicset_profile_parse(missing,strlen(missing));assert(p);
    assert(dicset_profile_candidate_key_alphabet(p)==0);
    dicset_profile_free(p);
    const char *unknown="[入力・変換]\n候補選択キー=独自配列\n";
    p=dicset_profile_parse(unknown,strlen(unknown));assert(p);
    assert(dicset_profile_candidate_key_alphabet(p)==0);
    dicset_profile_free(p);
}

int main(void)
{
    abbrev_profile_tests();
    candidate_key_profile_tests();
    const char data[]=
        "; synthetic fixture\n# no product data\n"
        "[辞書セット１]\n"
        "辞書セット名称=\"fixture-set\"\n"
        "システム辞書１=ON,1,/fixture/FIRST.dic,\n"
        "システム辞書２=\"OFF,1,/fixture/SECOND.dic,\"\n"
        "システム辞書３=\n"
        "システム辞書４=\"\"\n"
        "ユーザー辞書=must-not-be-used\n"
        "[unrelated]\nfixture=opaque,data\n"
        "[辞書セット０]\nシステム辞書０=ON,1,/fixture/LAST.dic,\n";
    dicset_profile *profile=dicset_profile_parse(data,sizeof(data)-1);
    assert(profile);
    /* Returned strings are owned by profile; lookup never exposes other keys. */
    const char *value=NULL;
    assert(dicset_profile_lookup(profile,"辞書セット１","辞書セット名称",&value)==0);
    assert(!strcmp(value,"fixture-set"));
    assert(dicset_profile_lookup(profile,"辞書セット１","システム辞書１",&value)==0);
    assert(!strcmp(value,"ON,1,/fixture/FIRST.dic,"));
    assert(dicset_profile_lookup(profile,"辞書セット１","システム辞書２",&value)==0);
    assert(!strcmp(value,"OFF,1,/fixture/SECOND.dic,"));
    value="unchanged";
    assert(dicset_profile_lookup(profile,"辞書セット１","システム辞書３",&value)==1);
    assert(!strcmp(value,"unchanged"));
    assert(dicset_profile_lookup(profile,"辞書セット１","システム辞書４",&value)==1);
    assert(dicset_profile_lookup(profile,"辞書セット１","システム辞書５",&value)==1);
    assert(dicset_profile_lookup(profile,"辞書セット１","ユーザー辞書",&value)<0);
    assert(dicset_profile_lookup(profile,"unrelated","fixture",&value)<0);
    assert(dicset_profile_lookup(profile,"辞書セット1","システム辞書１",&value)<0);
    assert(dicset_profile_lookup(profile,"辞書セット１","システム辞書1",&value)<0);
    assert(dicset_profile_lookup(profile,"辞書セット１１","システム辞書１",&value)<0);
    assert(dicset_profile_lookup(profile,"辞書セット１","システム辞書１１",&value)<0);
    assert(dicset_profile_lookup(profile,"辞書セット０","システム辞書０",&value)==0);
    assert(!strcmp(value,"ON,1,/fixture/LAST.dic,"));
    dicset_profile_free(profile);

    /* Synthetic names: never infer a name from the set index or LE number. */
    const char user_data[]=
        "[辞書セット１]\nユーザー辞書=1,first-learning.dic\n"
        "[辞書セット２]\nユーザー辞書=1,different-learning.dic\n"
        "[辞書セット３]\nユーザー辞書=2,other-type.dic\n"
        "[辞書セット４]\nユーザー辞書=1,../outside.dic\n"
        "[辞書セット５]\nユーザー辞書=1,/absolute.dic\n"
        "[辞書セット６]\nユーザー辞書=1,extra.dic,field\n"
        "[辞書セット７]\nユーザー辞書=1,\n"
        "[辞書セット８]\nユーザー辞書=1,..\n"
        "[辞書セット９]\nユーザー辞書=1,white space.dic\n"
        "[辞書セット０]\nユーザー辞書=1,last-learning.dic\n";
    profile=dicset_profile_parse(user_data,sizeof(user_data)-1);
    assert(profile);
    value="unchanged";
    assert(dicset_profile_userdic_value(profile,"辞書セット１","1,",&value)==0);
    assert(!strcmp(value,"1,first-learning.dic"));
    assert(dicset_profile_userdic_value(profile,"辞書セット２","1,",&value)==0);
    assert(!strcmp(value,"1,different-learning.dic"));
    assert(dicset_profile_userdic_value(profile,"辞書セット０","1,",&value)==0);
    assert(!strcmp(value,"1,last-learning.dic"));
    value="unchanged";
    assert(dicset_profile_userdic_value(profile,"辞書セット１","1,real-value.dic",&value)==1);
    assert(!strcmp(value,"unchanged"));
    assert(dicset_profile_userdic_value(profile,"辞書セット１","",&value)==1);
    assert(dicset_profile_userdic_value(profile,"辞書セット１","2,",&value)==1);
    assert(dicset_profile_userdic_value(profile,"辞書セット１","01,",&value)==1);
    assert(dicset_profile_userdic_value(profile,"辞書セット1","1,",&value)==1);
    assert(dicset_profile_userdic_value(profile,"辞書セット１１","1,",&value)==1);
    assert(!strcmp(value,"unchanged"));
    /* Mismatched type, unsafe name, empty name must not become a usable target. */
    const char *bad_sections[]={"辞書セット３","辞書セット４","辞書セット５",
        "辞書セット６","辞書セット７","辞書セット８","辞書セット９"};
    for(size_t i=0;i<sizeof(bad_sections)/sizeof(bad_sections[0]);++i){
        assert(dicset_profile_userdic_value(profile,bad_sections[i],"1,",&value)<0);
        assert(!strcmp(value,"unchanged"));
    }
    /* The old general lookup must not silently widen its approved target set. */
    assert(dicset_profile_lookup(profile,"辞書セット１","ユーザー辞書",&value)<0);
    dicset_profile_free(profile);
    profile=dicset_profile_parse("[辞書セット１]\n学習=fixture\n",
        strlen("[辞書セット１]\n学習=fixture\n"));
    assert(profile);
    assert(dicset_profile_userdic_value(profile,"辞書セット１","1,",&value)==1);
    assert(!strcmp(value,"unchanged"));
    dicset_profile_free(profile);

    REJECT("[辞書セット１]\nシステム辞書１=x\nシステム辞書１=y\n");
    REJECT("[辞書セット１]\nシステム辞書１=x\n[辞書セット１]\nシステム辞書２=y\n");
    REJECT("[辞書セット１]\nシステム辞書１=\"unterminated\n");
    REJECT("[辞書セット１]\nシステム辞書１=\"x\"garbage\n");
    REJECT("[辞書セット１]\nシステム辞書１=\"x\\\"y\"\n");
    REJECT("[辞書セット１]\nシステム辞書１=x\0hidden\n");
    REJECT("[broken\nx=y\n");
    REJECT("not-an-assignment\n");
    REJECT("\xff\xfe[\0s\0]\0");
    REJECT("[辞書セット１]\nシステム辞書１=\xc0\xaf\n");
    rejects(NULL,1);
    rejects("",1024u*1024u+1u);
    /* Input byte limit alone must not permit unbounded quadratic parsing. */
    char *many=malloc(100000);
    assert(many);
    size_t used=(size_t)snprintf(many,100000,"[fixture]\n");
    for (unsigned i=0;i<4097;i++)
        used+=(size_t)snprintf(many+used,100000-used,"key%u=x\n",i);
    rejects(many,used);
    used=0;
    for (unsigned i=0;i<129;i++)
        used+=(size_t)snprintf(many+used,100000-used,"[fixture%u]\n",i);
    rejects(many,used);
    free(many);
    return 0;
}
