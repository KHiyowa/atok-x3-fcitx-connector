#ifndef ATOK_HOST_ACCOUNT_H
#define ATOK_HOST_ACCOUNT_H
#include <pwd.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

/* Use NSS, never USER/LOGNAME or a fixture name. Keep our own copy: the LE
 * performs passwd lookups too, which may overwrite libc's static storage. */
static inline const char *host_account_name(void)
{
    static char *name;
    if (name) return name;
    struct passwd *account=getpwuid(geteuid());
    if (!account || account->pw_uid!=geteuid() || !account->pw_name ||
        !*account->pw_name || strlen(account->pw_name)>255 ||
        strchr(account->pw_name,'/') || !strcmp(account->pw_name,".") ||
        !strcmp(account->pw_name,"..")) return NULL;
    name=strdup(account->pw_name);
    return name;
}
#endif
