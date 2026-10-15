/* One-setting save policy: no product, GUI, or user-store dependencies. */
#include <assert.h>
#include <stdint.h>
#include "../../src/ipc/kana_save_policy.h"

#define VIEW(a) {sizeof(a)/sizeof((a)[0]), (a)}

int main(void)
{
    uint16_t section[]={0x5165,0x529b,0x30fb,0x5909,0x63db};
    uint16_t key[]={0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9};
    uint16_t kana[]={0x30ab,0x30ca,0x6f22}, roman[]={0xff32,0x6f22};
    uint16_t other[]={0x0041}, invalid[]={0xd800};
    aux_value texts[]={VIEW(section),VIEW(key),VIEW(kana)};
    uint32_t save[]={5,3,0x04200004,17,1};
    assert(!kana_save_allowed(save,5,texts,3,0));
    assert(kana_save_allowed(save,5,texts,3,1));
    texts[2]=(aux_value)VIEW(roman);
    assert(kana_save_allowed(save,5,texts,3,1));
    texts[2]=(aux_value)VIEW(other);
    assert(!kana_save_allowed(save,5,texts,3,1));
    texts[2]=(aux_value)VIEW(invalid);
    assert(!kana_save_allowed(save,5,texts,3,1));
    texts[2]=(aux_value)VIEW(kana);
    texts[1]=(aux_value)VIEW(other);
    assert(!kana_save_allowed(save,5,texts,3,1));
    texts[1]=(aux_value)VIEW(key);
    texts[0]=(aux_value)VIEW(other);
    assert(!kana_save_allowed(save,5,texts,3,1));
    texts[0]=(aux_value)VIEW(section);
    assert(!kana_save_allowed(save,4,texts,3,1));
    assert(!kana_save_allowed(save,5,texts,2,1));
    assert(!kana_save_allowed(save,5,NULL,3,1));
    for (uint32_t command=0x04200001;command<=0x0420000c;command++) {
        save[2]=command;
        assert(kana_save_allowed(save,5,texts,3,1)==(command==0x04200004));
    }
    save[2]=0x04200004; save[4]=2;
    assert(!kana_save_allowed(save,5,texts,3,1));
    save[4]=1; save[1]=4;
    assert(!kana_save_allowed(save,5,texts,3,1));

    uint32_t noop[]={5,1,0x04200004,31,0};
    assert(!kana_noop_save_allowed(noop,5,texts,1,0));
    assert(kana_noop_save_allowed(noop,5,texts,1,1));
    noop[4]=1;
    assert(!kana_noop_save_allowed(noop,5,texts,1,1));
    noop[4]=0; noop[2]=0x04200008;
    assert(!kana_noop_save_allowed(noop,5,texts,1,1));
    noop[2]=0x04200004;
    assert(!kana_noop_save_allowed(noop,5,NULL,1,1));

    uint32_t finish[]={4,0,0x0420000a,0};
    assert(!kana_finish_allowed(finish,4,0,0,1));
    assert(!kana_finish_allowed(finish,4,0,1,0));
    assert(kana_finish_allowed(finish,4,0,1,1));
    assert(!kana_finish_allowed(finish,3,0,1,1));
    assert(!kana_finish_allowed(finish,4,1,1,1));
    finish[2]=0x0420000b;
    assert(!kana_finish_allowed(finish,4,0,1,1));

    uint32_t reply[]={7,3,0x04300003,17,1,0,1};
    int mode=-1;
    assert(kana_mode_from_reply(reply,7,texts,3,17,&mode)==0 && mode==1);
    texts[2]=(aux_value)VIEW(roman);
    assert(kana_mode_from_reply(reply,7,texts,3,17,&mode)==0 && mode==0);
    texts[2]=(aux_value)VIEW(other); mode=42;
    assert(kana_mode_from_reply(reply,7,texts,3,17,&mode)<0 && mode==42);
    texts[2]=(aux_value)VIEW(kana);
    reply[4]=0;
    assert(kana_mode_from_reply(reply,7,texts,3,17,&mode)<0);
    reply[4]=1;
    assert(kana_mode_from_reply(reply,7,texts,3,18,&mode)<0);
    reply[2]=0x04300004;
    assert(kana_mode_from_reply(reply,7,texts,3,17,&mode)<0);
    return 0;
}
