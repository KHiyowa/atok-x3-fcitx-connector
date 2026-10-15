/* Local POSIX backend extracted from our diagnostic host; NOT a sandbox. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "le_host.h"
#include "native_store.h"
#include "iml/iml_fop.h"
#include "readonly_policy.h"
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <stdatomic.h>
#include <utime.h>

static atomic_int readonly_active;
static atomic_uint readonly_opens, readonly_reads, readonly_mutations, readonly_command;
static int readonly_diag(void)
{ const char *v=getenv("ATOK_IPC_DIAG"); return v && !strcmp(v,"1"); }
static void readonly_event(const char *event,unsigned a,unsigned b,unsigned c)
{
    if (readonly_diag()) fprintf(stderr,"READONLY_STYLE event=%s a=%u b=%u c=%u\n",event,a,b,c);
}
static int deny_mutation(const char *operation)
{
    if (!atomic_load(&readonly_active)) return 0;
    atomic_fetch_add(&readonly_mutations,1);
    readonly_event("deny",(unsigned)operation[0],(unsigned)EROFS,0);
    errno=EROFS; return 1;
}
int host_readonly_begin(uint32_t command)
{
    int expected=0;
    if (command!=0x04200005u && command!=0x04200006u) return -1;
    if (!atomic_compare_exchange_strong(&readonly_active,&expected,1)) return -1;
    atomic_store(&readonly_command,command);
    atomic_store(&readonly_opens,0); atomic_store(&readonly_reads,0);
    atomic_store(&readonly_mutations,0);
    return 0;
}
int host_readonly_end(void)
{
    if (!atomic_exchange(&readonly_active,0)) return -1;
    unsigned mutations=atomic_load(&readonly_mutations);
    readonly_event("end",atomic_load(&readonly_command),atomic_load(&readonly_opens),
                   (atomic_load(&readonly_reads)&0xffffu)|((mutations&0xffffu)<<16));
    return mutations ? -1 : 0;
}
static void *context_create(const char *le,int type,void *owner)
{ (void)le; (void)type; (void)owner; return calloc(1,1); }
static void context_free(void *ctx) { free(ctx); }
static int local_open(void *ctx,const char *path,int flags,...)
{
    (void)ctx; mode_t mode=0;
    if (atomic_load(&readonly_active)) {
        if (!readonly_open_flags(flags)) { (void)deny_mutation("open"); return -1; }
        atomic_fetch_add(&readonly_opens,1);
    }
    if (flags & (O_CREAT|O_TMPFILE)) {
        va_list ap; va_start(ap,flags); mode=(mode_t)va_arg(ap,int); va_end(ap);
    }
    struct host_path resolved;
    int writing=(flags&O_ACCMODE)!=O_RDONLY || (flags&(O_CREAT|O_TRUNC|O_APPEND));
    if (host_resolve_path(&resolved,path,writing)<0) return -1;
    int fd=open(resolved.name,flags|(host_native_mode()?O_NOFOLLOW:0),mode);
    host_release_path(&resolved); return fd;
}
#define LOCAL(ret,name,params,call) \
    static ret local_##name params { (void)ctx; return name call; }
LOCAL(int,close,(void *ctx,int fd),(fd))
static int local_creat(void *ctx,const char *p,mode_t m) { (void)ctx; if (deny_mutation("creat")) return -1; struct host_path r; if(host_resolve_path(&r,p,1)<0)return -1; int v=creat(r.name,m);host_release_path(&r);return v; }
static int local_ftruncate(void *ctx,int fd,off_t n) { (void)ctx; if (deny_mutation("ftruncate")) return -1; return ftruncate(fd,n); }
LOCAL(off_t,lseek,(void *ctx,int fd,off_t n,int w),(fd,n,w))
static ssize_t local_read(void *ctx,int fd,void *b,size_t n) { (void)ctx; if (atomic_load(&readonly_active)) atomic_fetch_add(&readonly_reads,1); return read(fd,b,n); }
static int local_truncate(void *ctx,const char *p,off_t n) { (void)ctx; if (deny_mutation("truncate")) return -1; struct host_path r; if(host_resolve_path(&r,p,1)<0)return -1; int v=truncate(r.name,n);host_release_path(&r);return v; }
static ssize_t local_write(void *ctx,int fd,const void *b,size_t n) { (void)ctx; if (deny_mutation("write")) return -1; return write(fd,b,n); }
static int local_link(void *ctx,const char *a,const char *b) { (void)ctx; if (deny_mutation("link")) return -1; if(host_native_mode()){errno=EACCES;return -1;} return link(a,b); }
static int local_readlink(void *ctx,const char *p,char *b,size_t n) { (void)ctx; struct host_path r; if(host_resolve_path(&r,p,0)<0)return -1; ssize_t v=readlink(r.name,b,n);host_release_path(&r);return (int)v; }
static int local_rename(void *ctx,const char *a,const char *b) { (void)ctx; if (deny_mutation("rename")) return -1; struct host_path x,y;if(host_resolve_path(&x,a,1)<0)return -1;if(host_resolve_path(&y,b,1)<0){host_release_path(&x);return -1;}int v=rename(x.name,y.name);host_release_path(&x);host_release_path(&y);return v; }
static int local_symlink(void *ctx,const char *a,const char *b) { (void)ctx; if (deny_mutation("symlink")) return -1; if(host_native_mode()){errno=EACCES;return -1;} return symlink(a,b); }
static int local_unlink(void *ctx,const char *p) { (void)ctx; if (deny_mutation("unlink")) return -1; struct host_path r;if(host_resolve_path(&r,p,1)<0)return -1;int v=unlink(r.name);host_release_path(&r);return v; }
static int local_chmod(void *ctx,const char *p,mode_t m) { (void)ctx; if (deny_mutation("chmod")) return -1; struct host_path r;if(host_resolve_path(&r,p,1)<0)return -1;int v=chmod(r.name,m);host_release_path(&r);return v; }
static int local_chown(void *ctx,const char *p,uid_t u,gid_t g) { (void)ctx; if (deny_mutation("chown")) return -1; struct host_path r;if(host_resolve_path(&r,p,1)<0)return -1;int v=chown(r.name,u,g);host_release_path(&r);return v; }
static int local_fchmod(void *ctx,int fd,mode_t m) { (void)ctx; if (deny_mutation("fchmod")) return -1; return fchmod(fd,m); }
static int local_fchown(void *ctx,int fd,uid_t u,gid_t g) { (void)ctx; if (deny_mutation("fchown")) return -1; return fchown(fd,u,g); }
static int local_utime(void *ctx,const char *p,const struct utimbuf *t) { (void)ctx; if (deny_mutation("utime")) return -1; struct host_path r;if(host_resolve_path(&r,p,1)<0)return -1;int v=utime(r.name,t);host_release_path(&r);return v; }
static int local_utimes(void *ctx,const char *p,const struct timeval *t) { (void)ctx; if (deny_mutation("utimes")) return -1; struct host_path r;if(host_resolve_path(&r,p,1)<0)return -1;int v=utimes(r.name,t);host_release_path(&r);return v; }
LOCAL(int,fstat,(void *ctx,int fd,struct stat *s),(fd,s))
static int local_lstat(void *ctx,const char *p,struct stat *s) { (void)ctx; struct host_path r;if(host_resolve_path(&r,p,0)<0)return -1;int v=lstat(r.name,s);host_release_path(&r);return v; }
static int local_stat(void *ctx,const char *p,struct stat *s) { (void)ctx; struct host_path r;if(host_resolve_path(&r,p,0)<0)return -1;int v=stat(r.name,s);host_release_path(&r);return v; }
static int local_access(void *ctx,const char *p,int m) { (void)ctx; struct host_path r;if(host_resolve_path(&r,p,(m&W_OK)!=0)<0)return -1;int v=access(r.name,m);host_release_path(&r);return v; }
LOCAL(int,closedir,(void *ctx,DIR *d),(d))
static DIR *local_opendir(void *ctx,const char *p) { (void)ctx; struct host_path r;if(host_resolve_path(&r,p,0)<0)return NULL;DIR *v=opendir(r.name);host_release_path(&r);return v; }
LOCAL(struct dirent *,readdir,(void *ctx,DIR *d),(d))
LOCAL(long,telldir,(void *ctx,DIR *d),(d))
static int local_mkdir(void *ctx,const char *p,mode_t m) { (void)ctx; if (deny_mutation("mkdir")) return -1; struct host_path r;if(host_resolve_path(&r,p,1)<0)return -1;int v=mkdir(r.name,m);host_release_path(&r);return v; }
static int local_rmdir(void *ctx,const char *p) { (void)ctx; if (deny_mutation("rmdir")) return -1; struct host_path r;if(host_resolve_path(&r,p,1)<0)return -1;int v=rmdir(r.name);host_release_path(&r);return v; }
static void local_rewinddir(void *ctx,DIR *d) { (void)ctx; rewinddir(d); }
static void local_seekdir(void *ctx,DIR *d,long n) { (void)ctx; seekdir(d,n); }

static int local_fcntl(void *ctx,int fd,int cmd,...)
{
    (void)ctx;
    if (cmd==F_GETFD || cmd==F_GETFL
#ifdef F_GETOWN
        || cmd==F_GETOWN
#endif
#ifdef F_GETSIG
        || cmd==F_GETSIG
#endif
#ifdef F_GETLEASE
        || cmd==F_GETLEASE
#endif
#ifdef F_GETPIPE_SZ
        || cmd==F_GETPIPE_SZ
#endif
       ) return fcntl(fd,cmd);
    if (cmd==F_GETLK || cmd==F_SETLK || cmd==F_SETLKW) {
        va_list ap; va_start(ap,cmd); struct flock *lock=va_arg(ap,struct flock *); va_end(ap);
        if (!lock) { errno=EINVAL; return -1; }
        if (atomic_load(&readonly_active)) readonly_event("lock",(unsigned)cmd,(unsigned)lock->l_type,(unsigned)lock->l_whence);
        return fcntl(fd,cmd,lock);
    }
    if (cmd==F_SETFD || cmd==F_SETFL
#ifdef F_SETOWN
        || cmd==F_SETOWN
#endif
#ifdef F_SETSIG
        || cmd==F_SETSIG
#endif
#ifdef F_SETLEASE
        || cmd==F_SETLEASE
#endif
#ifdef F_DUPFD
        || cmd==F_DUPFD
#endif
#ifdef F_DUPFD_CLOEXEC
        || cmd==F_DUPFD_CLOEXEC
#endif
#ifdef F_SETPIPE_SZ
        || cmd==F_SETPIPE_SZ
#endif
       ) {
        va_list ap; va_start(ap,cmd); int arg=va_arg(ap,int); va_end(ap);
        if (atomic_load(&readonly_active) &&
            ((cmd==F_SETFD && (arg&~FD_CLOEXEC)) ||
             (cmd==F_SETFL && (arg&~(O_NONBLOCK|O_ASYNC))))) {
            (void)deny_mutation("fcntl_metadata"); return -1;
        }
        if (atomic_load(&readonly_active) && cmd!=F_SETFD && cmd!=F_SETFL) {
            (void)deny_mutation("fcntl"); return -1;
        }
        return fcntl(fd,cmd,arg);
    }
    if (atomic_load(&readonly_active)) { (void)deny_mutation("fcntl"); return -1; }
    errno=EINVAL; return -1;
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
