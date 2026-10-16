#define _GNU_SOURCE
#include "native_store.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static int store=-1, lock_fd=-1;
static const char legacy[]="/var/lib/iiim/le/atokx3";
static int prefix(const char *path,const char *base)
{ size_t n=strlen(base); return !strncmp(path,base,n) && (!path[n] || path[n]=='/'); }

/* Walk from / without following symlinks, including ancestors of the store. */
static int open_directory(const char *path)
{
    if (!path || path[0]!='/' || strlen(path)>=PATH_MAX) { errno=EINVAL; return -1; }
    char copy[PATH_MAX]; strcpy(copy,path);
    int fd=open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if (fd<0) return -1;
    char *save=NULL;
    for (char *part=strtok_r(copy,"/",&save); part; part=strtok_r(NULL,"/",&save)) {
        if (!strcmp(part,".") || !strcmp(part,"..")) { close(fd); errno=EINVAL; return -1; }
        int next=openat(fd,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        int error=errno; close(fd); fd=next; errno=error;
        if (fd<0) return -1;
    }
    return fd;
}
int host_native_store(const char *path)
{
    if (store>=0) { errno=EBUSY; return -1; }
    int fd=open_directory(path); struct stat st;
    if (fd<0) return -1;
    if (fstat(fd,&st)<0 || st.st_uid!=geteuid() || (st.st_mode&077)) {
        close(fd); errno=EACCES; return -1;
    }
    int lock=openat(fd,".connector-lock",O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);
    if (lock<0) { close(fd); return -1; }
    if (fstat(lock,&st)<0 || !S_ISREG(st.st_mode) || st.st_uid!=geteuid() ||
        (st.st_mode&077) || st.st_nlink!=1 || flock(lock,LOCK_EX|LOCK_NB)<0) {
        close(lock); close(fd); errno=EBUSY; return -1;
    }
    store=fd; lock_fd=lock; (void)lock_fd; return 0;
}
int host_native_mode(void) { return store>=0; }
int host_native_store_dup(void)
{
    if (store<0) { errno=ENOENT; return -1; }
    return fcntl(store,F_DUPFD_CLOEXEC,3);
}
int host_resolve_path(struct host_path *result,const char *path,int writing)
{
    result->parent=-1;
    if (!path || strlen(path)>=sizeof(result->name)) { errno=EINVAL; return -1; }
    if (store<0) { strcpy(result->name,path); return 0; }
    if (!prefix(path,legacy)) {
        if (writing || !(prefix(path,"/opt/atokx3") || prefix(path,"/etc/opt/atokx3") ||
                         prefix(path,"/usr/lib/iiim/le/atokx3"))) { errno=EACCES; return -1; }
        /* Product files are read-only. Reject traversal and symlink leaves. */
        strcpy(result->name,path);
    } else {
        const char *relative=path+strlen(legacy);
        while (*relative=='/') ++relative;
        char copy[PATH_MAX]; strcpy(copy,relative);
        int fd=fcntl(store,F_DUPFD_CLOEXEC,3);
        if (fd<0) return -1;
        char *save=NULL, *part=strtok_r(copy,"/",&save), *leaf=".";
        while (part) {
            if (!strcmp(part,".") || !strcmp(part,"..")) { close(fd); errno=EACCES; return -1; }
            char *next=strtok_r(NULL,"/",&save);
            if (!next) { leaf=part; break; }
            int child=openat(fd,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
            int error=errno; close(fd); fd=child; errno=error;
            if (fd<0) return -1;
            part=next;
        }
        result->parent=fd;
        snprintf(result->name,sizeof(result->name),"/proc/self/fd/%d/%s",fd,leaf);
    }
    /* No symlink leaves; writable hardlinks must not escape the private store. */
    struct stat st;
    if (lstat(result->name,&st)==0 && (S_ISLNK(st.st_mode) ||
        (writing && S_ISREG(st.st_mode) && st.st_nlink!=1))) {
        host_release_path(result); errno=EACCES; return -1;
    }
    if (result->parent<0) {
        char copy[PATH_MAX]; strcpy(copy,path); char *save=NULL;
        for (char *p=strtok_r(copy,"/",&save); p; p=strtok_r(NULL,"/",&save)) {
            if (!strcmp(p,".") || !strcmp(p,"..")) { errno=EACCES; return -1; }
        }
    }
    return 0;
}
void host_release_path(struct host_path *path)
{ int error=errno; if (path->parent>=0) close(path->parent); path->parent=-1; errno=error; }
