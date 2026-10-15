#include <assert.h>
#include <stdint.h>
#include "../../src/ipc/kana_baseline.h"

#define VIEW(a) {sizeof(a)/sizeof((a)[0]), (a)}

int main(void)
{
    uint16_t section[]={0x5165,0x529b,0x30fb,0x5909,0x63db};
    uint16_t mode_key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9};
    uint16_t roman[]={0xff32,0x6f22},kana[]={0x30ab,0x30ca,0x6f22};
    uint16_t other_key[]={'f','i','x','t','u','r','e'},old[]={'o','l','d'},changed[]={'n','e','w'};
    uint16_t other_section[]={'u','n','r','e','l','a','t','e','d'},unknown[]={'?'};
    aux_value baseline_values[]={VIEW(section),VIEW(mode_key),VIEW(roman),VIEW(other_key),VIEW(old)};
    aux_value draft[]={VIEW(section),VIEW(mode_key),VIEW(kana),VIEW(other_key),VIEW(changed)};
    uint32_t reply[]={7,5,0x04300003,1,1,0,2};
    uint32_t save[]={5,5,0x04200004,30,2},out[5],ns=99;
    aux_value selected[3];kana_save_diagnostic diagnostic;
    kana_baseline *baseline=kana_baseline_new();assert(baseline);
    assert(kana_baseline_prepare_mode_only(baseline,save,5,draft,5,out,selected,&ns,&diagnostic)<0);
    assert(kana_baseline_record(baseline,reply,7,baseline_values,5,1)==0);
    /* Existing strict policy must still reject the additional change. */
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,out,selected,&ns)<0);
    assert(kana_baseline_prepare_mode_only(baseline,save,5,draft,5,out,selected,&ns,&diagnostic)==0);
    assert(out[0]==5 && out[1]==3 && out[2]==0x04200004 && out[3]==30 && out[4]==1 && ns==3);
    assert(selected[1].length==7 && selected[2].length==3 && selected[2].units[0]==0x30ab);
    assert(diagnostic.changed_mode==1 && diagnostic.changed_other==1);
    draft[2]=(aux_value)VIEW(roman);
    assert(kana_baseline_prepare_mode_only(baseline,save,5,draft,5,out,selected,&ns,&diagnostic)==0);
    assert(out[4]==0 && out[1]==1 && ns==1); /* Other change is not written. */
    draft[2]=(aux_value)VIEW(unknown);
    assert(kana_baseline_prepare_mode_only(baseline,save,5,draft,5,out,selected,&ns,&diagnostic)<0);
    draft[2]=(aux_value)VIEW(kana);draft[3]=(aux_value)VIEW(mode_key);
    assert(kana_baseline_prepare_mode_only(baseline,save,5,draft,5,out,selected,&ns,&diagnostic)<0);
    draft[3]=(aux_value)VIEW(other_key);save[4]=3;
    assert(kana_baseline_prepare_mode_only(baseline,save,5,draft,5,out,selected,&ns,&diagnostic)<0);
    save[4]=2;save[2]=0x04200008;
    assert(kana_baseline_prepare_mode_only(baseline,save,5,draft,5,out,selected,&ns,&diagnostic)<0);
    /* A different section is a genuine zero-pair request, never a write. */
    aux_value unrelated[]={VIEW(other_section),VIEW(other_key),VIEW(changed)};
    uint32_t other_save[]={5,3,0x04200004,31,1};
    assert(kana_baseline_prepare_mode_only(baseline,other_save,5,unrelated,3,out,selected,&ns,&diagnostic)==0);
    assert(out[4]==0 && out[1]==1 && ns==1 && out[3]==31);
    kana_baseline_free(baseline);
    return 0;
}
