/* Synthetic INI data only: no product profile or dictionary names. */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/ipc/dicset_profile.h"

static void rejects(const char *data, size_t bytes)
{
    dicset_profile *profile=dicset_profile_parse(data,bytes);
    assert(!profile);
}

#define REJECT(s) rejects(s,sizeof(s)-1)

int main(void)
{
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
