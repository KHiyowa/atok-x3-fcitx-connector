#include "kana_save_policy.h"
#include <stddef.h>

static int equal(const aux_value *v, const uint16_t *s, uint32_t n)
{
    if (!v || v->length != n || (n && (!v->units || !s))) return 0;
    for (uint32_t i=0;i<n;++i) if (v->units[i]!=s[i]) return 0;
    return 1;
}
static int known_value(const aux_value *v)
{
    static const uint16_t kana[]={0x30ab,0x30ca,0x6f22};
    static const uint16_t roman[]={0xff32,0x6f22};
    return equal(v,kana,3)||equal(v,roman,2);
}
int kana_save_allowed(const uint32_t *v,uint32_t ni,const aux_value *t,uint32_t ns,int enabled)
{
    static const uint16_t section[]={0x5165,0x529b,0x30fb,0x5909,0x63db};
    static const uint16_t key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9};
    return enabled==1 && v && ni==5 && ns==3 && t && v[0]==5 && v[1]==3 &&
        v[2]==0x04200004 && v[4]==1 && equal(&t[0],section,5) &&
        equal(&t[1],key,7) && known_value(&t[2]);
}
int kana_noop_save_allowed(const uint32_t *v,uint32_t ni,const aux_value *t,uint32_t ns,int enabled)
{
    if (!t || !t[0].length || !t[0].units) return 0;
    for (uint32_t i=0;i<t[0].length;i++) {
        uint16_t c=t[0].units[i];
        if (!c) return 0;
        if (c>=0xd800&&c<=0xdbff) {
            if (++i>=t[0].length || t[0].units[i]<0xdc00 || t[0].units[i]>0xdfff) return 0;
        } else if (c>=0xdc00&&c<=0xdfff) return 0;
    }
    return enabled==1 && v && ni==5 && ns==1 && t && v[0]==5 && v[1]==1 &&
        v[2]==0x04200004 && v[4]==0;
}
int kana_finish_allowed(const uint32_t *v,uint32_t ni,uint32_t ns,int enabled,int pending)
{
    return enabled==1 && pending==1 && v && ni==4 && ns==0 &&
        v[0]==4 && v[1]==0 && v[2]==0x0420000a;
}
int kana_mode_from_reply(const uint32_t *v,uint32_t ni,const aux_value *t,uint32_t ns,uint32_t token,int *mode)
{
    static const uint16_t section[]={0x5165,0x529b,0x30fb,0x5909,0x63db};
    static const uint16_t key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9};
    if (!v || !t || !mode || ni!=7 || ns!=3 || v[0]!=7 || v[1]!=3 ||
        v[2]!=0x04300003 || v[3]!=token || v[4]!=1 || v[5]!=0 || v[6]!=1 ||
        !equal(&t[0],section,5) || !equal(&t[1],key,7) || !known_value(&t[2])) return -1;
    *mode=equal(&t[2],(const uint16_t[]){0x30ab,0x30ca,0x6f22},3)?1:0;
    return 0;
}
