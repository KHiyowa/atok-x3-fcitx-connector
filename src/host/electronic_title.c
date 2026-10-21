/* Recover a missing electronic-dictionary display name from the formal field
 * of a known product DRT header. The header is treated as untrusted bytes. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "electronic_title.h"
#include <errno.h>
#include <fcntl.h>
#include <iconv.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define DRT_HEADER_SIZE 128u
#define DRT_TITLE_OFFSET 64u
#define DRT_TITLE_BYTES 64u
#define DRT_NAME_MAX 255u

static const char drt_prefix[] = "/opt/atokx3/share/systemdic/";
static const char *const drt_components[] = { "opt", "atokx3", "share", "systemdic" };
#define DRT_COMPONENT_COUNT (sizeof(drt_components)/sizeof(drt_components[0]))

static int title_unit_allowed(uint32_t c)
{
    return c!=0 && c>=0x20 && c!=0x7f;
}

static int valid_utf16_title(const UTFCHAR *s,size_t n)
{
    if (!s || !n) return 0;
    for (size_t i=0;i<n;++i) {
        uint32_t c=s[i];
        if (c>=0xd800 && c<=0xdbff) {
            if (i+1>=n) return 0;
            uint32_t d=s[i+1];
            if (d<0xdc00 || d>0xdfff) return 0;
            ++i;
        } else if (c>=0xdc00 && c<=0xdfff) return 0;
        if (!title_unit_allowed(c)) return 0;
    }
    return 1;
}

int atok_electronic_title_decode(const unsigned char *header,size_t n,atok_text *out)
{
    if (!out) return 0;
    *out=(atok_text){0};
    if (!header || n<DRT_HEADER_SIZE) return 0;
    if (memcmp(header,"DRT\0",4)!=0) return 0;
    if (memcmp(header+8,"ATOK",4)!=0) return 0;

    const unsigned char *raw=header+DRT_TITLE_OFFSET;
    size_t len=0;
    while (len<DRT_TITLE_BYTES && raw[len]) ++len;
    if (len==0 || len==DRT_TITLE_BYTES) return 0;

    iconv_t cd=iconv_open("UTF-16LE","CP932");
    if (cd==(iconv_t)-1) return 0;

    char input[DRT_TITLE_BYTES];
    memcpy(input,raw,len);
    char *in=input;
    size_t inleft=len;
    /* One spare UTF-16 unit keeps room for the implicit terminator. */
    UTFCHAR buffer[DRT_TITLE_BYTES+1];
    char *outp=(char *)buffer;
    size_t outleft=(sizeof(buffer)/sizeof(buffer[0])-1)*sizeof(UTFCHAR);
    int ok=0;
    for (;;) {
        size_t rc=iconv(cd,&in,&inleft,&outp,&outleft);
        if (rc!=(size_t)-1) break;
        if (errno==E2BIG) { ok=-1; break; }
        /* EILSEQ/EINVAL (and anything unexpected) is a strict failure: no
           transliteration, no ignored bytes, no replacement name. */
        ok=-1; break;
    }
    if (ok==0 && inleft==0) {
        /* Flush the stateful conversion. CP932 is stateless, but a complete
           conversion still must report success. */
        if (iconv(cd,NULL,NULL,&outp,&outleft)==(size_t)-1) ok=-1;
    }
    iconv_close(cd);
    if (ok<0 || inleft!=0) return 0;

    size_t produced=(sizeof(buffer)/sizeof(buffer[0])-1)*sizeof(UTFCHAR)-outleft;
    if (produced%sizeof(UTFCHAR)) return 0;
    size_t units=produced/sizeof(UTFCHAR);
    if (units==0 || units>DRT_TITLE_BYTES || !valid_utf16_title(buffer,units)) return 0;

    UTFCHAR *copy=calloc(units+1,sizeof(*copy));
    if (!copy) return 0;
    memcpy(copy,buffer,units*sizeof(*copy));
    out->data=copy;
    out->length=units;
    return 1;
}

static int ascii_drt_basename(const atok_text *path,char *name,size_t cap)
{
    const size_t prefix_length=sizeof(drt_prefix)-1;
    if (!path || !path->data || path->length<=prefix_length) return 0;
    /* The only accepted form is the exact fixed absolute prefix followed by a
       plain ASCII basename. Relative paths, other prefixes and traversal forms
       are rejected before any filesystem access. */
    for (size_t i=0;i<prefix_length;++i)
        if (path->data[i]!=(unsigned char)drt_prefix[i]) return 0;
    const size_t length=path->length-prefix_length;
    if (!length || length>DRT_NAME_MAX || length+1>cap) return 0;
    for (size_t i=0;i<length;++i) {
        uint32_t c=path->data[prefix_length+i];
        /* The same conservative ASCII basename alphabet as the existing
           dictionary profile validator: no slash, traversal or metadata. */
        if (!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
              c=='.'||c=='_'||c=='-')) return 0;
        name[i]=(char)c;
    }
    name[length]='\0';
    if (name[0]=='.') return 0; /* includes "." and ".." plus dot-leading names */
    if (length<5) return 0;
    if (strcmp(name+length-4,".drt")!=0) return 0;
    return 1;
}

int atok_electronic_title_read(const atok_text *path,atok_text *out)
{
    if (!out) return 0;
    *out=(atok_text){0};
    char name[DRT_NAME_MAX+1];
    if (!ascii_drt_basename(path,name,sizeof(name))) return 0;

    int dir=-1;
    /* Walk from the filesystem root so the fixed absolute prefix cannot be
       redirected by a symlink between validation and open. */
    dir=open("/",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if (dir<0) return 0;
    for (size_t i=0;i<DRT_COMPONENT_COUNT;++i) {
        int next=openat(dir,drt_components[i],O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        int saved=errno;
        close(dir);
        if (next<0) { errno=saved; return 0; }
        dir=next;
    }
    int fd=openat(dir,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    int saved=errno;
    close(dir);
    if (fd<0) { errno=saved; return 0; }

    struct stat st;
    if (fstat(fd,&st)<0 || !S_ISREG(st.st_mode) || st.st_size<(off_t)DRT_HEADER_SIZE) {
        close(fd);
        return 0;
    }
    unsigned char header[DRT_HEADER_SIZE];
    size_t got=0;
    while (got<sizeof(header)) {
        ssize_t n=pread(fd,header+got,sizeof(header)-got,(off_t)got);
        if (n<0) {
            if (errno==EINTR) continue;
            close(fd);
            return 0;
        }
        if (n==0) { close(fd); return 0; }
        got+=(size_t)n;
    }
    close(fd);
    return atok_electronic_title_decode(header,sizeof(header),out);
}
