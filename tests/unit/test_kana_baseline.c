/* Native bulk save must collapse to one verified field or a real no-op. */
#include <assert.h>
#include <stdint.h>
#include "../../src/ipc/kana_baseline.h"

#define VIEW(a) {sizeof(a)/sizeof((a)[0]), (a)}

int main(void)
{
    uint16_t section[]={0x5165,0x529b,0x30fb,0x5909,0x63db};
    uint16_t mode_key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9};
    uint16_t roman[]={0xff32,0x6f22}, kana[]={0x30ab,0x30ca,0x6f22};
    uint16_t other_key[]={'f','i','x','t','u','r','e'}, original[]={'o','l','d'}, changed[]={'n','e','w'};
    uint16_t unknown[]={'u','n','k','n','o','w','n'};
    aux_value read[]={VIEW(section),VIEW(mode_key),VIEW(roman),VIEW(other_key),VIEW(original)};
    aux_value draft[]={VIEW(section),VIEW(mode_key),VIEW(kana),VIEW(other_key),VIEW(original)};
    uint32_t get_reply[]={7,5,0x04300003,1,1,0,2};
    uint32_t save[]={5,5,0x04200004,0x1e,2}, output[5], ns=99;
    aux_value selected[3];
    kana_baseline *baseline=kana_baseline_new();
    assert(baseline);
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)<0);
    assert(kana_baseline_record(baseline,get_reply,7,read,5,1)==0);
    roman[0]='X'; /* Recording must own values, not retain borrowed LE memory. */
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)==0);
    assert(ns==3 && output[0]==5 && output[1]==3 && output[2]==0x04200004 && output[3]==0x1e && output[4]==1);
    assert(selected[0].length==5 && selected[1].length==7 && selected[2].length==3);
    assert(selected[2].units[0]==0x30ab);
    roman[0]=0xff32;
    draft[2]=(aux_value)VIEW(roman);
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)==0);
    assert(ns==1 && output[1]==1 && output[3]==0x1e && output[4]==0);
    draft[2]=(aux_value)VIEW(kana);
    draft[4]=(aux_value)VIEW(changed);
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)<0);
    kana_save_diagnostic diagnostic={0};
    assert(kana_baseline_prepare_save_diagnosed(baseline,save,5,draft,5,output,selected,&ns,&diagnostic)<0);
    assert(diagnostic.reason==KANA_SAVE_OTHER_CHANGED);
    assert(diagnostic.changed_other==1 && diagnostic.changed_mode==1);
    assert(diagnostic.key_fingerprint!=0);
    draft[4]=(aux_value)VIEW(original);
    assert(kana_baseline_prepare_save_diagnosed(baseline,save,5,draft,5,output,selected,&ns,&diagnostic)==0);
    assert(diagnostic.reason==KANA_SAVE_ACCEPTED && diagnostic.changed_other==0);
    draft[3]=(aux_value)VIEW(mode_key);
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)<0);
    draft[3]=(aux_value)VIEW(unknown);
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)<0);
    draft[3]=(aux_value)VIEW(other_key);
    draft[2]=(aux_value)VIEW(unknown);
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)<0);
    draft[2]=(aux_value)VIEW(kana);
    /* GUI reads every category before it saves: recording a second section
     * must not discard the first; unchanged non-target sections are no-ops. */
    uint16_t secondary[]={'s','y','n','t','h','e','t','i','c'};
    aux_value second[]={VIEW(secondary),VIEW(other_key),VIEW(original)};
    uint32_t second_reply[]={7,3,0x04300003,2,1,0,1};
    assert(kana_baseline_record(baseline,second_reply,7,second,3,2)==0);
    uint32_t second_save[]={5,3,0x04200004,31,1};
    assert(kana_baseline_prepare_save(baseline,second_save,5,second,3,output,selected,&ns)==0);
    assert(ns==1 && output[4]==0 && output[3]==31);
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)==0);
    assert(ns==3 && output[4]==1);
    /* Once a fresh read observes the committed kana mode, restoring Roman is
     * an ordinary single-field change against that new live baseline. */
    aux_value kana_read[]={VIEW(section),VIEW(mode_key),VIEW(kana),VIEW(other_key),VIEW(original)};
    assert(kana_baseline_record(baseline,get_reply,7,kana_read,5,1)==0);
    draft[2]=(aux_value)VIEW(roman);
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)==0);
    assert(ns==3 && output[4]==1 && selected[2].length==2 && selected[2].units[0]==0xff32);
    draft[2]=(aux_value)VIEW(kana);
    save[2]=0x04200008;
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)<0);
    save[2]=0x04200004; save[4]=3;
    assert(kana_baseline_prepare_save(baseline,save,5,draft,5,output,selected,&ns)<0);
    kana_baseline_free(baseline);
    baseline=kana_baseline_new();
    get_reply[3]=9;
    assert(kana_baseline_record(baseline,get_reply,7,read,5,1)<0);
    assert(kana_baseline_prepare_save(baseline,(uint32_t[]){5,5,0x04200004,30,2},5,draft,5,output,selected,&ns)<0);
    kana_baseline_free(baseline);
    return 0;
}
