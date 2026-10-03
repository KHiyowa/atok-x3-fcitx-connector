/* Local POSIX backend extracted from our diagnostic host; NOT a sandbox. */
#define _GNU_SOURCE
#include "le_host.h"
#include "iml/iml_fop.h"
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
static void *context_create(const char *le,int type,void *owner)
{ (void)le; (void)type; (void)owner; return calloc(1,1); }
static void context_free(void *ctx) { free(ctx); }
static int local_open(void *ctx,const char *path,int flags,...)
{
    (void)ctx; mode_t mode=0;
    if (flags & O_CREAT) {
        va_list ap; va_start(ap,flags); mode=va_arg(ap,int); va_end(ap);
    }
    return open(path,flags,mode);
}
#define LOCAL(ret,name,params,call) \
    static ret local_##name params { (void)ctx; return name call; }
LOCAL(int,close,(void *ctx,int fd),(fd))
LOCAL(int,creat,(void *ctx,const char *p,mode_t m),(p,m))
LOCAL(int,ftruncate,(void *ctx,int fd,off_t n),(fd,n))
LOCAL(off_t,lseek,(void *ctx,int fd,off_t n,int w),(fd,n,w))
LOCAL(ssize_t,read,(void *ctx,int fd,void *b,size_t n),(fd,b,n))
LOCAL(int,truncate,(void *ctx,const char *p,off_t n),(p,n))
LOCAL(ssize_t,write,(void *ctx,int fd,const void *b,size_t n),(fd,b,n))
LOCAL(int,link,(void *ctx,const char *a,const char *b),(a,b))
LOCAL(int,readlink,(void *ctx,const char *p,char *b,size_t n),(p,b,n))
LOCAL(int,rename,(void *ctx,const char *a,const char *b),(a,b))
LOCAL(int,symlink,(void *ctx,const char *a,const char *b),(a,b))
LOCAL(int,unlink,(void *ctx,const char *p),(p))
LOCAL(int,chmod,(void *ctx,const char *p,mode_t m),(p,m))
LOCAL(int,chown,(void *ctx,const char *p,uid_t u,gid_t g),(p,u,g))
LOCAL(int,fchmod,(void *ctx,int fd,mode_t m),(fd,m))
LOCAL(int,fchown,(void *ctx,int fd,uid_t u,gid_t g),(fd,u,g))
LOCAL(int,utime,(void *ctx,const char *p,const struct utimbuf *t),(p,t))
LOCAL(int,utimes,(void *ctx,const char *p,const struct timeval *t),(p,t))
LOCAL(int,fstat,(void *ctx,int fd,struct stat *s),(fd,s))
LOCAL(int,lstat,(void *ctx,const char *p,struct stat *s),(p,s))
LOCAL(int,stat,(void *ctx,const char *p,struct stat *s),(p,s))
LOCAL(int,access,(void *ctx,const char *p,int m),(p,m))
LOCAL(int,closedir,(void *ctx,DIR *d),(d))
LOCAL(DIR *,opendir,(void *ctx,const char *p),(p))
LOCAL(struct dirent *,readdir,(void *ctx,DIR *d),(d))
LOCAL(long,telldir,(void *ctx,DIR *d),(d))
LOCAL(int,mkdir,(void *ctx,const char *p,mode_t m),(p,m))
LOCAL(int,rmdir,(void *ctx,const char *p),(p))
static void local_rewinddir(void *ctx,DIR *d) { (void)ctx; rewinddir(d); }
static void local_seekdir(void *ctx,DIR *d,long n) { (void)ctx; seekdir(d,n); }
static int local_fcntl(void *ctx,int fd,int cmd,...)
{
    (void)ctx;
    if (cmd==F_GETFD || cmd==F_GETFL) return fcntl(fd,cmd);
    va_list ap; va_start(ap,cmd); unsigned long arg=va_arg(ap,unsigned long); va_end(ap);
    return fcntl(fd,cmd,arg);
}
void *host_file_function(const char *name)
{
    static iml_fop_basic_fopset_t table={
        local_close,local_creat,local_ftruncate,local_lseek,local_open,
        local_read,local_truncate,local_write,local_link,local_readlink,
        local_rename,local_symlink,local_unlink,local_chmod,local_chown,
        local_fchmod,local_fchown,NULL,local_utime,local_utimes,
        local_fstat,local_lstat,local_stat,local_access,local_closedir,
        local_opendir,local_readdir,local_rewinddir,local_seekdir,
        local_telldir,local_mkdir,local_rmdir,local_fcntl};
    if (!strcmp(name,"_fopc_create")) return context_create;
    if (!strcmp(name,"_fopc_free")) return context_free;
    if (!strcmp(name,"_fop_basicfopset")) return &table;
    fprintf(stderr,"unsupported file function: %s\n",name); _Exit(9);
}
