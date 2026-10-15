/* Native Save payload validation checks framing, not setting semantics. */
#include <assert.h>
#include <stdint.h>
#include "../../src/ipc/native_save_policy.h"

#define VIEW(a) {sizeof(a)/sizeof((a)[0]), (a)}

int main(void)
{
    uint16_t section[]={'f','i','x','t','u','r','e'};
    uint16_t key[]={'a','n','y','-','k','e','y'};
    uint16_t arbitrary[]={'n','o','t','-','a','n','-','e','n','u','m'};
    uint16_t second_key[]={'o','t','h','e','r'},second_value[]={'4','2'};
    aux_value values[]={VIEW(section),VIEW(key),VIEW(arbitrary),VIEW(second_key),VIEW(second_value)};
    uint32_t one[]={5,3,0x04200004,30,1};
    uint32_t many[]={5,5,0x04200004,30,2};
    assert(native_save_payload_allowed(4,one,5,values,3));
    one[3]=0;
    assert(native_save_payload_allowed(4,one,5,values,3));
    one[3]=30;
    assert(native_save_payload_allowed(4,many,5,values,5));
    /* Original duplicate-setting semantics belong to LE, not this gateway. */
    values[3]=(aux_value)VIEW(key);
    assert(native_save_payload_allowed(4,many,5,values,5));
    values[3]=(aux_value)VIEW(second_key);
    assert(!native_save_payload_allowed(3,many,5,values,5));
    assert(!native_save_payload_allowed(4,many,4,values,5));
    assert(!native_save_payload_allowed(4,many,5,values,3));
    assert(!native_save_payload_allowed(4,many,5,NULL,5));
    uint32_t extra_int[]={6,3,0x04200004,30,1,99};
    assert(!native_save_payload_allowed(4,extra_int,6,values,3));
    many[4]=0xffffffffu;
    assert(!native_save_payload_allowed(4,many,5,values,5));
    many[4]=2;many[2]=0x04200003;
    assert(!native_save_payload_allowed(4,many,5,values,5));
    many[2]=0x04200007;
    assert(!native_save_payload_allowed(4,many,5,values,5));
    many[2]=0x04200004;
    uint16_t bad[]={0xd800};values[2]=(aux_value)VIEW(bad);
    assert(!native_save_payload_allowed(4,many,5,values,5));
    values[2]=(aux_value)VIEW(arbitrary);
    uint16_t embedded_nul[]={'a',0,'b'};
    values[2]=(aux_value)VIEW(embedded_nul);
    assert(!native_save_payload_allowed(4,many,5,values,5));
    values[2]=(aux_value)VIEW(arbitrary);
    uint32_t noop[]={5,1,0x04200004,31,0};
    assert(native_save_payload_allowed(4,noop,5,values,1));
    assert(!native_save_payload_allowed(4,noop,5,values,0));
    uint32_t finish[]={4,0,0x0420000a,0};
    assert(native_save_payload_allowed(4,finish,4,NULL,0));
    assert(!native_save_payload_allowed(4,finish,4,values,1));
    uint32_t style[]={4,2,0x04200008,0};
    assert(native_save_payload_allowed(4,style,4,values,2));
    assert(!native_save_payload_allowed(4,style,4,values,1));
    style[2]=0x04200009;
    assert(native_save_payload_allowed(4,style,4,values,2));
    style[1]=3;
    assert(!native_save_payload_allowed(4,style,4,values,2));
    uint32_t style_finish[]={4,1,0x0420000b,0};
    assert(native_save_payload_allowed(4,style_finish,4,values,1));
    assert(!native_save_payload_allowed(4,style_finish,4,NULL,0));
    return 0;
}
