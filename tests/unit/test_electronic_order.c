/* Synthetic private profiles only; never run against a product/user store. */
#define _GNU_SOURCE
#define main electronic_order_worker_main
#include "../../src/worker/main.c"
#undef main

/* The settings-refresh fallback can recreate ordinary sessions; these fixtures
 * never dispatch that path, but the linker still needs the host symbols. */
int host_create(uint32_t id){(void)id;return -1;}
int host_destroy(uint32_t id){(void)id;return 0;}
#include <assert.h>

static char profile_path[PATH_MAX];
static void profile(const char *text)
{
    FILE *f=fopen(profile_path,"w");assert(f);
    assert(fputs(text,f)>=0);assert(fclose(f)==0);
    assert(chmod(profile_path,0600)==0);
}
static void expect_order(const char **names,int count,const int *expected)
{
    atok_text paths[10]={{0}};int order[10];
    for(int i=0;i<count;i++){
        uint32_t n=0;paths[i].data=utf8_to_units(names[i],&n);
        assert(paths[i].data);paths[i].length=n;
    }
    build_edict_order(paths,count,order);
    for(int i=0;i<count;i++){assert(order[i]==expected[i]);free(paths[i].data);}
}
int main(void)
{
    umask(077);
    const char *tmp=getenv("TMPDIR");assert(tmp&&tmp[0]=='/');
    char root[PATH_MAX],users[PATH_MAX],account[PATH_MAX];
    assert(snprintf(root,sizeof root,"%s/edict-order-XXXXXX",tmp)>0);
    assert(mkdtemp(root));assert(host_native_store(root)==0);
    assert(snprintf(users,sizeof users,"%s/users",root)<(int)sizeof users);
    assert(mkdir(users,0700)==0);
    const char *user=host_account_name();assert(user);
    assert(snprintf(account,sizeof account,"%s/%s",users,user)<(int)sizeof account);
    assert(mkdir(account,0700)==0);
    assert(snprintf(profile_path,sizeof profile_path,"%s/atokx3.aen",account)<(int)sizeof profile_path);
    const char *paths[]={"/synthetic/third.drt","/synthetic/second.drt","/synthetic/first.drt"};
    const int identity[]={0,1,2},configured[]={2,1,0};
    expect_order(paths,3,identity); /* Missing profile is a safe fallback. */
    profile("[辞書引き]\n日本語辞書１=ON,1,first.drt\n日本語辞書２=ON,1,second.drt\n日本語辞書３=ON,1,third.drt\n");
    expect_order(paths,3,configured);
    expect_order(paths,3,configured); /* Repeated queries must not rotate. */
    profile("[辞書引き]\n日本語辞書１０=ON,1,first.drt\n日本語辞書１１=ON,1,second.drt\n日本語辞書３０=ON,1,third.drt\n");
    expect_order(paths,3,configured); /* Numeric, not lexical slot priority. */
    profile("[辞書引き]\n日本語辞書１=ON,1,first.drt\n英語辞書１=ON,1,first.drt\n英語辞書２=ON,1,second.drt\n");
    expect_order(paths,3,configured); /* Cross-list duplicates are emitted once. */
    const char *ambiguous[]={"/one/shared.drt","/synthetic/first.drt","/two/shared.drt"};
    const int unique_first[]={1,0,2};
    profile("[辞書引き]\n日本語辞書１=ON,1,shared.drt\n日本語辞書２=ON,1,first.drt\n");
    expect_order(ambiguous,3,unique_first); /* Never alias equal basenames. */
    const char *unicode[]={"/synthetic/second.drt","/synthetic/合成辞書.drt","/synthetic/first.drt"};
    const int unicode_first[]={1,0,2};
    profile("[辞書引き]\n日本語辞書１=ON,1,合成辞書.drt\n");
    expect_order(unicode,3,unicode_first);
    profile("[辞書引き]\n日本語辞書１=ON,1,FIRST.DRT\n");
    expect_order(paths,3,identity); /* Do not guess a case-insensitive identity. */
    profile("[辞書引き]\n日本語辞書１=broken\n");
    expect_order(paths,3,identity);
    profile("[辞書引き]\n日本語辞書１=ON,1,first.drt\n");
    assert(chmod(profile_path,0666)==0);
    expect_order(paths,3,identity); /* Retain private-profile permission checks. */
    return 0;
}
