#define _GNU_SOURCE
#include <assert.h>
#include <pwd.h>
#include <sys/wait.h>
#include <unistd.h>
static struct passwd account;
static int missing;
static struct passwd *lookup(uid_t uid)
{ (void)uid; return missing ? NULL : &account; }
#define getpwuid lookup
#include "account.h"
#undef getpwuid

int main(void)
{
    /* Each child starts with an empty cache. No fixture probe account needed. */
    const char *cases[]={"vm-user", "", ".", "..", "../other", NULL, "missing", "wrong-uid"};
    for (unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        pid_t child=fork(); assert(child>=0);
        if (!child) {
            char name[32];
            if (cases[i]) strcpy(name,cases[i]);
            account.pw_name=cases[i] ? name : NULL;
            account.pw_uid=geteuid()+(i==7);
            missing=i==6;
            setenv("USER","probe",1); setenv("LOGNAME","probe",1);
            const char *result=host_account_name();
            if (i==0) {
                assert(result && !strcmp(result,"vm-user"));
                strcpy(name,"overwritten");
                assert(!strcmp(host_account_name(),"vm-user"));
            } else assert(!result);
            _exit(0);
        }
        int status; assert(waitpid(child,&status,0)==child);
        assert(WIFEXITED(status) && WEXITSTATUS(status)==0);
    }
    return 0;
}
