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
#define DRT_PATH_MAX 4096u
#define DRT_COMPONENT_MAX 255u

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

/* Convert one validated UTF-16 path component to its exact UTF-8 filename.
   Rejecting malformed Unicode and control characters avoids ambiguous paths. */
static int path_component_utf8(const UTFCHAR *units,size_t count,char *out,size_t cap)
{
    size_t used=0;
    if (!count || count>DRT_COMPONENT_MAX) return 0;
    if ((count==1&&units[0]=='.') || (count==2&&units[0]=='.'&&units[1]=='.')) return 0;
    for (size_t i=0;i<count;++i) {
        uint32_t c=units[i];
        if (c==0 || c<0x20 || c==0x7f || c=='/') return 0;
        if (c>=0xd800&&c<=0xdbff) {
            if (++i>=count || units[i]<0xdc00 || units[i]>0xdfff) return 0;
            c=0x10000+((c-0xd800)<<10)+(units[i]-0xdc00);
        } else if (c>=0xdc00&&c<=0xdfff) return 0;
        unsigned char bytes[4]; size_t n;
        if (c<0x80) { bytes[0]=(unsigned char)c; n=1; }
        else if (c<0x800) { bytes[0]=0xc0|(c>>6); bytes[1]=0x80|(c&0x3f); n=2; }
        else if (c<0x10000) { bytes[0]=0xe0|(c>>12); bytes[1]=0x80|((c>>6)&0x3f); bytes[2]=0x80|(c&0x3f); n=3; }
        else { bytes[0]=0xf0|(c>>18); bytes[1]=0x80|((c>>12)&0x3f); bytes[2]=0x80|((c>>6)&0x3f); bytes[3]=0x80|(c&0x3f); n=4; }
        if (used+n>=cap) return 0;
        memcpy(out+used,bytes,n); used+=n;
    }
    out[used]='\0';
    return 1;
}

int atok_electronic_title_read(const atok_text *path,atok_text *out)
{
    if (!out) return 0;
    *out=(atok_text){0};
    if (!path || !path->data || path->length<2 || path->length>DRT_PATH_MAX || path->data[0]!='/') return 0;

    int dir=-1;
    dir=open("/",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if (dir<0) return 0;
    size_t start=1;
    while (start<path->length) {
        size_t end=start;
        while (end<path->length && path->data[end]!='/') ++end;
        char component[DRT_COMPONENT_MAX*4+1];
        if (!path_component_utf8(path->data+start,end-start,component,sizeof(component))) { close(dir); return 0; }
        int leaf=end==path->length;
        int flags=O_RDONLY|O_NOFOLLOW|O_CLOEXEC|(leaf?O_NONBLOCK:O_DIRECTORY);
        int next=openat(dir,component,flags);
        int saved=errno;
        close(dir);
        if (next<0) { errno=saved; return 0; }
        if (leaf) { dir=next; break; }
        dir=next;
        start=end+1;
        if (start==path->length) { close(dir); return 0; }
    }
    int fd=dir;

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
