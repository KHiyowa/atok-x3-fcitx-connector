#include "native_save_policy.h"
#include <stdint.h>

static int valid_utf16(const aux_value *v)
{
    if (v->length > AUX_WIRE_MAX_UNITS || (v->length && !v->units)) return 0;
    for (uint32_t i=0; i<v->length; ++i) {
        uint16_t c=v->units[i];
        if (c==0) return 0;
        if (c>=0xd800 && c<=0xdbff) {
            if (++i>=v->length || v->units[i]<0xdc00 || v->units[i]>0xdfff) return 0;
        } else if (c>=0xdc00 && c<=0xdfff) return 0;
    }
    return 1;
}

int native_save_payload_allowed(uint32_t index, const uint32_t *ints,
                                uint32_t ni, const aux_value *texts, uint32_t ns)
{
    if (index!=4 || !ints || ni<4 || ni>AUX_WIRE_MAX_VALUES || ns>AUX_WIRE_MAX_VALUES ||
        (ns && !texts) || ints[0]!=ni)
        return 0;
    if (ints[2]==0x0420000a) return ni==4 && ns==0 && ints[0]==4 && ints[1]==0;
    if (ints[2]==0x0420000b) {
        if (ni!=4 || ns!=1 || ints[0]!=4 || ints[1]!=1) return 0;
    } else if (ints[2]==0x04200008 || ints[2]==0x04200009) {
        if (ni!=4 || ns!=2 || ints[0]!=4 || ints[1]!=2) return 0;
    } else if (ints[2]==0x04200004) {
        if (ni!=5 || ints[1]!=ns || (uint64_t)ns!=1u+2u*(uint64_t)ints[4]) return 0;
    } else return 0;
    for (uint32_t i=0; i<ns; ++i) if (!valid_utf16(&texts[i])) return 0;
    return 1;
}
