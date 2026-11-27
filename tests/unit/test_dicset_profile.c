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
    abbrev_profile_value("ON,1,/資料 名.dar",0); /* saved label omitted */
    const char short_off[]="[省入力データ]\nシステムデータ１=OFF,1,Second Fixture.DAR\n";
    dicset_profile *short_profile=dicset_profile_parse(short_off,sizeof(short_off)-1);assert(short_profile);
    struct dicset_abbrev_fields short_fields={0};
    assert(dicset_profile_abbrev_value(short_profile,"省入力データ","システムデータ１",&short_fields)==0);
    assert(short_fields.failure==DICSET_ABBREV_OK&&short_fields.field_count==3);
    assert(short_fields.flag_length==3&&!memcmp(short_fields.flag,"OFF",3));
    assert(short_fields.basename_length==strlen("Second Fixture.DAR"));
    dicset_profile_free(short_profile);
    abbrev_profile_value("",0); /* explicit empty */
    const char *bad[]={"ON,1,name,label,extra","BROKEN,1,name,label","ON,2,name,label",
        "ON,1","ON,1,,label","ON,1,name,tab\tlabel",
        "ON,1,name,control\001label"};
    for(size_t i=0;i<sizeof(bad)/sizeof(bad[0]);++i)abbrev_profile_value(bad[i],-1);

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
