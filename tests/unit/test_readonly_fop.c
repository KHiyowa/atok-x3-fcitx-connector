#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "iml/iml_fop.h"
#include "readonly_policy.h"

extern void *host_file_function(const char *name);
extern int host_readonly_begin(uint32_t command);
extern int host_readonly_end(void);

int main(void)
{
    uint32_t values[]={4,1,0x04200005u,123};
    assert(readonly_style_query_shape(values,4,1));
    values[2]=0x04200006u;
    assert(readonly_style_query_shape(values,4,1));
    assert(!readonly_style_query_shape(values,3,1));
    values[2]=0x04200009u;
    assert(!readonly_style_query_shape(values,4,1));
    iml_fop_basic_fopset_t *f=host_file_function("_fop_basicfopset");
    char path[]="/tmp/atok-readonly-XXXXXX", bytes[4];
    int writer=mkstemp(path);
    assert(writer>=0 && write(writer,"safe",4)==4);
    // This is a write-denial mechanism, not a request authorization list.
    // New read-only callers must not need a new command-id exception here.
    const uint32_t commands[]={0x04200003u,0x04200005u,0x04200006u,0xdeadbeefu};
    for (size_t i=0;i<sizeof(commands)/sizeof(commands[0]);++i) {
        uint32_t command=commands[i];
        assert(host_readonly_begin(command)==0);
        int reader=f->fop_open(NULL,path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
        assert(reader>=0 && f->fop_read(NULL,reader,bytes,4)==4);
        assert(!memcmp(bytes,"safe",4));
        struct flock lock={.l_type=F_RDLCK,.l_whence=SEEK_SET};
        assert(f->fop_fcntl(NULL,reader,F_SETLK,&lock)==0);
        lock.l_type=F_WRLCK;
        assert(f->fop_fcntl(NULL,reader,F_SETLK,&lock)<0 && errno==EBADF);
        assert(f->fop_fcntl(NULL,reader,F_GETLK,&lock)==0);
        assert(f->fop_fcntl(NULL,reader,F_SETFL,O_NONBLOCK)==0);
        lock.l_type=F_UNLCK;
        assert(f->fop_fcntl(NULL,reader,F_SETLK,&lock)==0);
        assert(f->fop_close(NULL,reader)==0);
        assert(f->fop_open(NULL,"/tmp/atok-readonly-not-present",O_RDONLY)<0 && errno==ENOENT);
        assert(host_readonly_begin(command)<0);
        assert(host_readonly_end()==0);
        assert(host_readonly_begin(command)==0);
        assert(f->fop_write(NULL,writer,"bad!",4)<0 && errno==EROFS);
        assert(f->fop_open(NULL,path,O_RDWR|O_TRUNC)<0 && errno==EROFS);
        assert(f->fop_creat(NULL,path,0600)<0 && errno==EROFS);
        assert(f->fop_ftruncate(NULL,writer,0)<0 && errno==EROFS);
        assert(f->fop_truncate(NULL,path,0)<0 && errno==EROFS);
        assert(f->fop_link(NULL,path,"/tmp/atok-readonly-link")<0 && errno==EROFS);
        assert(f->fop_rename(NULL,path,"/tmp/atok-readonly-rename")<0 && errno==EROFS);
        assert(f->fop_symlink(NULL,path,"/tmp/atok-readonly-symlink")<0 && errno==EROFS);
        assert(f->fop_unlink(NULL,path)<0 && errno==EROFS);
        assert(f->fop_chmod(NULL,path,0600)<0 && errno==EROFS);
        assert(f->fop_fchmod(NULL,writer,0600)<0 && errno==EROFS);
        assert(f->fop_chown(NULL,path,(uid_t)-1,(gid_t)-1)<0 && errno==EROFS);
        assert(f->fop_fchown(NULL,writer,(uid_t)-1,(gid_t)-1)<0 && errno==EROFS);
        assert(f->fop_utime(NULL,path,NULL)<0 && errno==EROFS);
        assert(f->fop_utimes(NULL,path,NULL)<0 && errno==EROFS);
        assert(f->fop_mkdir(NULL,"/tmp/atok-readonly-dir",0700)<0 && errno==EROFS);
        assert(f->fop_rmdir(NULL,"/tmp/atok-readonly-dir")<0 && errno==EROFS);
        assert(host_readonly_end()<0);
    }
    assert(lseek(writer,0,SEEK_SET)==0 && read(writer,bytes,4)==4 && !memcmp(bytes,"safe",4));
    assert(lseek(writer,0,SEEK_SET)==0 && f->fop_write(NULL,writer,"okay",4)==4);
    assert(lseek(writer,0,SEEK_SET)==0 && read(writer,bytes,4)==4 && !memcmp(bytes,"okay",4));
    assert(close(writer)==0 && unlink(path)==0);
    return 0;
}
