#ifndef ATOK_READONLY_POLICY_H
#define ATOK_READONLY_POLICY_H
#include <stdint.h>
#include <fcntl.h>

static inline int readonly_style_query_shape(const uint32_t *v, uint32_t ni, uint32_t ns)
{
    return v && ni == 4 && ns == 1 && v[0] == 4 && v[1] == 1 &&
           (v[2] == 0x04200005u || v[2] == 0x04200006u);
}

static inline int readonly_open_flags(int flags)
{
    int benign=O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW|O_DIRECTORY|O_LARGEFILE;
#ifdef O_PATH
    benign|=O_PATH;
#endif
#ifdef O_DIRECT
    benign|=O_DIRECT;
#endif
    return (flags&O_ACCMODE)==O_RDONLY && (flags&~benign)==0;
}

static inline int readonly_style_units(const uint16_t *s,uint32_t n)
{
    uint32_t i;
    if (n>4096 || (n && !s)) return 0;
    for (i=0;i<n;++i) {
        uint16_t c=s[i];
        if (!c) return 0;
        if (c>=0xd800 && c<=0xdbff) {
            if (++i>=n || s[i]<0xdc00 || s[i]>0xdfff) return 0;
        }
        else if (c>=0xdc00 && c<=0xdfff) return 0;
    }
    return 1;
}

#endif
