#include "../../src/ipc/aux_wire.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    const uint32_t ints[] = {0, 0x12345678};
    uint16_t a[] = {0x65e5, 0x672c};
    uint16_t b[] = {0xd83d, 0xde00};
    aux_value in[] = {{2, a}, {0, NULL}, {2, b}}, *out = NULL;
    unsigned char *wire = NULL;
    size_t length = 0;
    uint32_t ix = 0, ni = 0, ns = 0;
    assert(aux_wire_encode(4, ints, 2, in, 3, &wire, &length) == 0);
    assert(length == 12 + 8 + 4 + 4 + 4 + 8);
    assert(aux_wire_decode(wire, length, &ix, &ni, &out, &ns) == 0);
    assert(ix == 4);
    assert(ni == 2 && ns == 3 && out[0].length == 2 && out[0].units[0] == 0x65e5);
    assert(out[1].length == 0 && out[1].units == NULL);
    assert(out[2].units[0] == 0xd83d && out[2].units[1] == 0xde00);
    aux_wire_values_free(out, ns); free(wire); wire = NULL;
    assert(aux_wire_encode(4, NULL, 0, NULL, 0, &wire, &length) == 0);
    assert(length == 12);
    free(wire);
    wire = NULL;
    assert(aux_wire_encode(5, ints, 2, in, 3, &wire, &length) == 0);
    assert(aux_wire_decode(wire, length, &ix, &ni, &out, &ns) == 0);
    assert(ix == 5 && ni == 2 && ns == 3);
    aux_wire_values_free(out, ns); free(wire); wire = NULL;
    assert(aux_wire_encode(3, NULL, 0, NULL, 0, &wire, &length) < 0);
    {
        uint16_t lone_surrogate[] = {0xd800};
        aux_value invalid = {1, lone_surrogate};
        assert(aux_wire_encode(4, NULL, 0, &invalid, 1, &wire, &length) < 0);
    }
    {
        uint16_t embedded_nul[] = {'a', 0, 'b'};
        aux_value invalid = {3, embedded_nul};
        assert(aux_wire_encode(4, NULL, 0, &invalid, 1, &wire, &length) < 0);
    }
    {
        unsigned char embedded_nul[] = {
            0,0,0,4, 0,0,0,0, 0,0,0,1, 0,0,0,3,
            0,'a', 0,0, 0,'b'
        };
        assert(aux_wire_decode(embedded_nul, sizeof(embedded_nul), &ix, &ni, &out, &ns) < 0);
    }
    {
        unsigned char malformed[] = {0,0,0,1, 0,0,0,0, 0,0,0,1, 0,0,0,1};
        assert(aux_wire_decode(malformed, sizeof(malformed), &ix, &ni, &out, &ns) < 0);
    }
    {
        unsigned char malformed[] = {0,0,0,4, 0,0,0,0, 0,0,0,1, 0,0,0,1, 0xd8,0, 0,0};
        assert(aux_wire_decode(malformed, sizeof(malformed), &ix, &ni, &out, &ns) < 0);
    }
    return 0;
}
