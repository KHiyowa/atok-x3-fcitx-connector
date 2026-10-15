#define _GNU_SOURCE
#include "native_store.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc,char **argv)
{
    if (argc==2) return host_native_store(argv[1])<0 ? 0 : 1;
    char root[]="/tmp/opencode/native-store-XXXXXX";
    assert(mkdtemp(root)); assert(host_native_store(root)==0);
    struct host_path p;
    assert(host_resolve_path(&p,"/var/lib/iiim/le/atokx3/file",1)==0);
    int fd=open(p.name,O_WRONLY|O_CREAT|O_EXCL,0600); assert(fd>=0);
    assert(write(fd,"keep",4)==4); close(fd); host_release_path(&p);
    assert(host_resolve_path(&p,"/var/lib/iiim/le/atokx3/../escape",1)<0);
    assert(host_resolve_path(&p,"/var/lib/iiim/le/atokx3evil/file",1)<0);
    assert(host_resolve_path(&p,"/opt/atokx3/share/file",1)<0);
    assert(host_resolve_path(&p,"/home/user/dictionary",0)<0);
    assert(host_resolve_path(&p,"/opt/atokx3/../../etc/passwd",0)<0);
    char linkpath[PATH_MAX], hardpath[PATH_MAX], source[PATH_MAX];
    snprintf(source,sizeof(source),"%s/file",root);
    snprintf(linkpath,sizeof(linkpath),"%s/link",root);
    assert(symlink("/tmp",linkpath)==0);
    assert(host_resolve_path(&p,"/var/lib/iiim/le/atokx3/link/escape",1)<0);
    assert(host_resolve_path(&p,"/var/lib/iiim/le/atokx3/link",1)<0);
    snprintf(hardpath,sizeof(hardpath),"%s/hard",root); assert(link(source,hardpath)==0);
    assert(host_resolve_path(&p,"/var/lib/iiim/le/atokx3/hard",1)<0);
    pid_t child=fork(); assert(child>=0);
    if (!child) { execl(argv[0],argv[0],root,NULL); _exit(2); }
    int status; assert(waitpid(child,&status,0)==child);
    assert(WIFEXITED(status) && WEXITSTATUS(status)==0);
    unlink(linkpath); unlink(hardpath); unlink(source);
    snprintf(source,sizeof(source),"%s/.connector-lock",root); unlink(source); rmdir(root);
    puts("PASS native store remap, traversal/symlink/hardlink and external-write refusal, exclusive store lock");
    return 0;
}
