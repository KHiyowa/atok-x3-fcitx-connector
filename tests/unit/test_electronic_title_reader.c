/* Run ONLY with an empty private tmpfs mounted at the fixed asset directory.
 * This fixture never runs against installed product assets. */
#define _GNU_SOURCE
#include "electronic_title.h"
#include <assert.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
#include <uchar.h>

#define ROOT "/opt/atokx3/share/systemdic/"
static void expect_units(const UTFCHAR *units,size_t n,int wanted)
{
    atok_text path={(UTFCHAR *)units,n},title={0};
    assert(atok_electronic_title_read(&path,&title)==wanted);
    if(wanted)assert(title.length==5&&title.data[4]==0x3042);
    else assert(!title.data&&!title.length);
    free(title.data);
}
static void expect(const char *name,int wanted)
{
    UTFCHAR units[512];size_t n=strlen(name);assert(n<512);
    for(size_t i=0;i<n;i++)units[i]=(unsigned char)name[i];
    expect_units(units,n,wanted);
}
int main(void)
{
    // A caller must explicitly attest that this is an empty disposable fixture.
    const char *flag=getenv("ATOK_TITLE_READER_PRIVATE_FIXTURE");
    assert(flag&&!strcmp(flag,"1"));
    unsigned char header[128]={0};memcpy(header,"DRT\0",4);memcpy(header+8,"ATOK",4);
    memcpy(header+64,"TEST\x82\xa0",6);
    int fd=open(ROOT "fixture.drt",O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);assert(fd>=0);
    assert(write(fd,header,sizeof(header))==sizeof(header));assert(close(fd)==0);
    expect(ROOT "fixture.drt",1);
    // Discover by the validated file format, not a filename/extension list.
    for(size_t i=0;i<4;++i) {
        const char *names[]={ROOT "ANY_VENDOR.DRT",ROOT "Other-Edition.DrT",
                             ROOT "registered data.bin",ROOT "no-extension"};
        fd=open(names[i],O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);assert(fd>=0);
        assert(write(fd,header,sizeof(header))==sizeof(header));assert(close(fd)==0);
        expect(names[i],1);
    }
    // A dictionary explicitly registered by the LE need not live in the
    // product's fixed systemdic directory, nor have an ASCII-only basename.
    char directory[]="/tmp/atok-title-reader-private-XXXXXX";assert(mkdtemp(directory));
    char registered[1024];assert(snprintf(registered,sizeof(registered),"%s/日本語の 辞典.DRT",directory)>0);
    fd=open(registered,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);assert(fd>=0);
    assert(write(fd,header,sizeof(header))==sizeof(header));assert(close(fd)==0);
    UTFCHAR registered_units[1024];size_t prefix=strlen(directory);
    for(size_t i=0;i<prefix;++i)registered_units[i]=(unsigned char)directory[i];
    const char16_t suffix[]=u"/日本語の 辞典.DRT";
    for(size_t i=0;i<sizeof(suffix)/sizeof(suffix[0])-1;++i)registered_units[prefix+i]=(UTFCHAR)suffix[i];
    expect_units(registered_units,prefix+sizeof(suffix)/sizeof(suffix[0])-1,1);
    assert(symlink("fixture.drt",ROOT "link.drt")==0);expect(ROOT "link.drt",0);
    assert(mkfifo(ROOT "fifo.drt",0600)==0);expect(ROOT "fifo.drt",0);
    assert(mkdir(ROOT "dir.drt",0700)==0);expect(ROOT "dir.drt",0);
    expect(ROOT "../systemdic/fixture.drt",0);
    expect(ROOT "sub/../fixture.drt",0);
    expect(ROOT ".fixture.drt",0);
    expect("fixture.drt",0);expect("/etc/passwd",0);
    assert(chmod(ROOT "fixture.drt",0000)==0);expect(ROOT "fixture.drt",0);
    assert(chmod(ROOT "fixture.drt",0600)==0);
    fd=open(ROOT "short.drt",O_WRONLY|O_CREAT|O_EXCL,0600);assert(fd>=0);
    assert(write(fd,header,127)==127);assert(close(fd)==0);expect(ROOT "short.drt",0);
    assert(symlink("/etc",ROOT "escape")==0);expect(ROOT "escape/passwd.drt",0);
    return 0;
}
