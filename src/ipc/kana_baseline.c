#include "kana_baseline.h"
#include <stdlib.h>
#include <string.h>

#define CAP (1024u * 1024u)
#define MAX_SECTIONS 64u
typedef struct { uint32_t n; uint16_t *p; } owned;
typedef struct { uint32_t count, token; owned *v; size_t bytes; } section;
struct kana_baseline { uint32_t count; size_t bytes; section v[MAX_SECTIONS]; };

static int valid(const uint16_t *p,uint32_t n) {
    if(n&&!p)return 0;
    for(uint32_t i=0;i<n;i++){uint16_t c=p[i];if(!c)return 0;if(c>=0xd800&&c<=0xdbff){if(++i>=n||p[i]<0xdc00||p[i]>0xdfff)return 0;}else if(c>=0xdc00&&c<=0xdfff)return 0;}
    return 1;
}
static int equal(const owned *a,const aux_value *b){if(a->n!=b->length)return 0;return !a->n||!memcmp(a->p,b->units,(size_t)a->n*2);}
static void drop(section *s){if(s->v){for(uint32_t i=0;i<s->count;i++)free(s->v[i].p);free(s->v);}memset(s,0,sizeof(*s));}
static int copy_value(owned *d,const aux_value *s){if(!valid(s->units,s->length))return -1;d->p=s->length?malloc((size_t)s->length*2):NULL;if(s->length&&!d->p)return -1;d->n=s->length;if(s->length)memcpy(d->p,s->units,(size_t)s->length*2);return 0;}
kana_baseline *kana_baseline_new(void){kana_baseline *b=calloc(1,sizeof(kana_baseline));if(b)b->bytes=sizeof(*b);return b;}
void kana_baseline_free(kana_baseline *b){if(b){for(uint32_t i=0;i<b->count;i++)drop(&b->v[i]);free(b);}}

int kana_baseline_record(kana_baseline *b,const uint32_t *iv,uint32_t ni,const aux_value *s,uint32_t ns,uint32_t token){
    if(!b||!iv||!s||ni!=7||ns<1||ns>2048||iv[0]!=7||iv[1]!=ns||iv[2]!=0x04300003||iv[3]!=token||!token||iv[4]!=1||iv[5]!=0||iv[6]!=(ns-1)/2||!(ns&1))return -1;
    size_t bytes=sizeof(section)+(size_t)ns*sizeof(owned);for(uint32_t i=0;i<ns;i++){if(s[i].length>32768||!valid(s[i].units,s[i].length))return -1;size_t n=(size_t)s[i].length*2;if(bytes>CAP-n)return -1;bytes+=n;}
    for(uint32_t i=1;i<ns;i+=2)for(uint32_t j=1;j<i;j+=2)if(s[i].length==s[j].length&&(!s[i].length||!memcmp(s[i].units,s[j].units,(size_t)s[i].length*2)))return -1;
    owned *values=calloc(ns,sizeof(*values));if(!values)return -1;
    for(uint32_t i=0;i<ns;i++)if(copy_value(&values[i],&s[i])<0){for(uint32_t j=0;j<ns;j++)free(values[j].p);free(values);return -1;}
    uint32_t at=b->count;for(uint32_t i=0;i<b->count;i++)if(equal(&b->v[i].v[0],&s[0])){at=i;break;}
    size_t old=at<b->count?b->v[at].bytes:0;
    if((at==b->count&&b->count>=MAX_SECTIONS)||b->bytes-old>CAP-bytes){for(uint32_t i=0;i<ns;i++)free(values[i].p);free(values);return -1;}
    section next={.count=ns,.token=token,.v=values,.bytes=bytes};
    if(at==b->count)b->count++;else drop(&b->v[at]);b->v[at]=next;b->bytes=b->bytes-old+bytes;return 0;
}

int kana_baseline_prepare_save_diagnosed(const kana_baseline *b,const uint32_t *iv,uint32_t ni,const aux_value *s,uint32_t ns,uint32_t out[5],aux_value selected[3],uint32_t *ons,kana_save_diagnostic *d){
    if(d){memset(d,0,sizeof(*d));d->reason=KANA_SAVE_INVALID;}
    const section *diagbase=NULL;
    if(b&&s&&ns&&s[0].units&&s[0].length<=32768)for(uint32_t i=0;i<b->count;i++)if(equal(&b->v[i].v[0],&s[0])){if(diagbase){diagbase=NULL;break;}diagbase=&b->v[i];}
    if(d&&diagbase&&ns==diagbase->count&&ns>=3&&(ns&1)&&valid(s[0].units,s[0].length)){
        static const uint16_t sec[]={0x5165,0x529b,0x30fb,0x5909,0x63db},key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9};
        int input=s[0].length==5&&!memcmp(s[0].units,sec,sizeof(sec));
        for(uint32_t i=1;i+1<ns;i+=2){if(s[i].length>32768||s[i+1].length>32768||!valid(s[i].units,s[i].length)||!valid(s[i+1].units,s[i+1].length))continue;
            int j=-1;for(uint32_t k=1;k<diagbase->count;k+=2)if(equal(&diagbase->v[k],&s[i])){j=(int)k;break;}if(j<0)continue;
            int mode=input&&s[i].length==7&&!memcmp(s[i].units,key,sizeof(key));
            if(mode)d->changed_mode=!equal(&diagbase->v[j+1],&s[i+1]);
            else if(!equal(&diagbase->v[j+1],&s[i+1])){d->changed_other++;if(!d->key_fingerprint){uint64_t h=1469598103934665603ULL;for(uint32_t k=0;k<s[i].length;k++){h^=s[i].units[k];h*=1099511628211ULL;}d->key_fingerprint=h?h:1;}}
        }
    }
    if(!b||!iv||!s||!out||!selected||!ons||ni!=5||ns<1||!(ns&1)||iv[0]!=5||iv[1]!=ns||iv[2]!=0x04200004||!iv[3]||iv[4]!=(ns-1)/2)return -1;
    const section *base=NULL;for(uint32_t i=0;i<b->count;i++)if(equal(&b->v[i].v[0],&s[0])){if(base)return -1;base=&b->v[i];}
    if(!base||base->count!=ns||s[0].length>32768||!valid(s[0].units,s[0].length)||!equal(&base->v[0],&s[0])){if(d)d->reason=KANA_SAVE_NO_BASELINE;return -1;}
    static const uint16_t target_section[]={0x5165,0x529b,0x30fb,0x5909,0x63db};
    static const uint16_t target_key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9};
    static const uint16_t mode_roman[]={0xff32,0x6f22},mode_kana[]={0x30ab,0x30ca,0x6f22};
    int is_input=s[0].length==5&&!memcmp(s[0].units,target_section,sizeof(target_section));
    int target=0,differs=0;
    for(uint32_t i=1;i<ns;i+=2){if(s[i].length>32768||s[i+1].length>32768||!valid(s[i].units,s[i].length)||!valid(s[i+1].units,s[i+1].length))return -1;
        for(uint32_t j=1;j<i;j+=2)if(s[i].length==s[j].length&&(!s[i].length||!memcmp(s[i].units,s[j].units,(size_t)s[i].length*2)))return -1;
        int found=-1;for(uint32_t j=1;j<base->count;j+=2)if(equal(&base->v[j],&s[i])){if(found>=0)return -1;found=(int)j;}if(found<0)return -1;
        int is_target=is_input&&s[i].length==7&&!memcmp(s[i].units,target_key,sizeof(target_key));
        if(is_target){target=1;int prior_roman=equal(&base->v[found+1],&(aux_value){2,(uint16_t*)mode_roman});int prior_kana=equal(&base->v[found+1],&(aux_value){3,(uint16_t*)mode_kana});if((!prior_roman&&!prior_kana)||!((s[i+1].length==2&&!memcmp(s[i+1].units,mode_roman,sizeof(mode_roman)))||(s[i+1].length==3&&!memcmp(s[i+1].units,mode_kana,sizeof(mode_kana)))))return -1;differs|=!equal(&base->v[found+1],&s[i+1]);}
         else if(!equal(&base->v[found+1],&s[i+1])){if(d)d->reason=KANA_SAVE_OTHER_CHANGED;return -1;}
    }
    if(!is_input){out[0]=5;out[1]=1;out[2]=iv[2];out[3]=iv[3];out[4]=0;selected[0]=(aux_value){base->v[0].n,base->v[0].p};*ons=1;if(d)d->reason=KANA_SAVE_ACCEPTED;return 0;}
    if(!target)return -1;
    if(differs){static const uint16_t section_name[]={0x5165,0x529b,0x30fb,0x5909,0x63db};int idx=0;for(uint32_t i=1;i<ns;i+=2)if(s[i].length==7&&!memcmp(s[i].units,target_key,sizeof(target_key)))idx=(int)i;if(!idx)return -1;out[0]=5;out[1]=3;out[2]=iv[2];out[3]=iv[3];out[4]=1;selected[0]=(aux_value){5,(uint16_t*)section_name};selected[1]=(aux_value){7,(uint16_t*)target_key};selected[2]=s[idx+1];*ons=3;if(d)d->reason=KANA_SAVE_ACCEPTED;return 0;}
    out[0]=5;out[1]=1;out[2]=iv[2];out[3]=iv[3];out[4]=0;selected[0]=(aux_value){base->v[0].n,base->v[0].p};*ons=1;if(d)d->reason=KANA_SAVE_ACCEPTED;return 0;
}
int kana_baseline_prepare_save(const kana_baseline *b,const uint32_t *iv,uint32_t ni,const aux_value *s,uint32_t ns,uint32_t out[5],aux_value selected[3],uint32_t *ons){return kana_baseline_prepare_save_diagnosed(b,iv,ni,s,ns,out,selected,ons,NULL);}

int kana_baseline_prepare_mode_only(const kana_baseline *b,const uint32_t *iv,uint32_t ni,const aux_value *s,uint32_t ns,uint32_t out[5],aux_value selected[3],uint32_t *ons,kana_save_diagnostic *d){
    static const uint16_t sec[]={0x5165,0x529b,0x30fb,0x5909,0x63db},key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9},roman[]={0xff32,0x6f22},kana[]={0x30ab,0x30ca,0x6f22};
    if(d){memset(d,0,sizeof(*d));d->reason=KANA_SAVE_INVALID;}
    if(!iv||!s||!out||!selected||!ons||ni!=5||iv[0]!=5||iv[1]!=ns||iv[2]!=0x04200004||!iv[3]||iv[4]!=(ns?((ns-1)/2):0)||ns<1||!(ns&1)||ns>4097)return -1;
    size_t bytes=0;for(uint32_t i=0;i<ns;i++){if(s[i].length>32768||!valid(s[i].units,s[i].length)||bytes>CAP-(size_t)s[i].length*2)return -1;bytes+=(size_t)s[i].length*2;}
    for(uint32_t i=1;i<ns;i+=2)for(uint32_t j=1;j<i;j+=2)if(s[i].length==s[j].length&&(!s[i].length||!memcmp(s[i].units,s[j].units,(size_t)s[i].length*2)))return -1;
    int input=s[0].length==5&&!memcmp(s[0].units,sec,sizeof(sec));
    out[0]=5;out[2]=iv[2];out[3]=iv[3];out[4]=0;selected[0]=s[0];*ons=1;
    if(!input){out[1]=1;if(d)d->reason=KANA_SAVE_ACCEPTED;return 0;}
    int target=-1;for(uint32_t i=1;i<ns;i+=2)if(s[i].length==7&&!memcmp(s[i].units,key,sizeof(key)))target=(int)i;
    if(target<0||!b)return -1;
    const section *base=NULL;for(uint32_t i=0;i<b->count;i++)if(equal(&b->v[i].v[0],&s[0])){if(base)return -1;base=&b->v[i];}
    if(!base)return -1;
    int bi=-1;for(uint32_t i=1;i<base->count;i+=2)if(equal(&base->v[i],&s[target]))bi=(int)i;
    if(bi<0)return -1;
    int prior_r=base->v[bi+1].n==2&&!memcmp(base->v[bi+1].p,roman,sizeof(roman));
    int prior_k=base->v[bi+1].n==3&&!memcmp(base->v[bi+1].p,kana,sizeof(kana));
    int now_r=s[target+1].length==2&&!memcmp(s[target+1].units,roman,sizeof(roman));
    int now_k=s[target+1].length==3&&!memcmp(s[target+1].units,kana,sizeof(kana));
    if((!prior_r&&!prior_k)||(!now_r&&!now_k))return -1;
    int changed=!equal(&base->v[bi+1],&s[target+1]);
    if(d){d->changed_mode=changed;for(uint32_t i=1;i<ns;i+=2){if((int)i==target)continue;for(uint32_t j=1;j<base->count;j+=2)if(equal(&base->v[j],&s[i])){if(!equal(&base->v[j+1],&s[i+1]))d->changed_other++;break;}}}
    if(changed){out[1]=3;out[4]=1;selected[0]=(aux_value){5,(uint16_t*)sec};selected[1]=(aux_value){7,(uint16_t*)key};selected[2]=s[target+1];*ons=3;}else out[1]=1;
    if(d)d->reason=KANA_SAVE_ACCEPTED;
    return 0;
}
