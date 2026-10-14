#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include "iml/iml_fop.h"
#include "readonly_policy.h"

extern void *host_file_function(const char *);
extern int host_readonly_begin(uint32_t);
extern int host_readonly_end(void);

int main(void)
{
    assert(readonly_open_flags(O_RDONLY|O_NOFOLLOW|O_DIRECTORY));
    assert(readonly_open_flags(O_RDONLY|O_LARGEFILE));
    iml_fop_basic_fopset_t *f=host_file_function("_fop_basicfopset");
    assert(host_readonly_begin(0x04200005u)==0);
    assert(f->fop_write(NULL,-1,"x",1)<0 && errno==EROFS);
    assert(host_readonly_end()<0);
    char path[]="/tmp/atok-readlock-XXXXXX";
    int writer=mkstemp(path);
    assert(writer>=0 && close(writer)==0);
    int reader=open(path,O_RDONLY);
    assert(reader>=0);
    assert(host_readonly_begin(0x04200006u)==0);
    struct flock lock={.l_type=F_WRLCK,.l_whence=SEEK_SET};
    assert(f->fop_fcntl(NULL,reader,F_SETLK,&lock)<0 && errno==EBADF);
    lock.l_type=F_RDLCK;
    assert(f->fop_fcntl(NULL,reader,F_GETLK,&lock)==0);
    assert(f->fop_fcntl(NULL,reader,F_SETFL,O_NONBLOCK)==0);
    assert(host_readonly_end()==0);
    assert(host_readonly_begin(0x04200006u)==0);
    assert(f->fop_open(NULL,"/tmp",O_TMPFILE|O_RDONLY,0600)<0 && errno==EROFS);
    assert(host_readonly_end()<0);
    assert(close(reader)==0 && unlink(path)==0);
    return 0;
}
