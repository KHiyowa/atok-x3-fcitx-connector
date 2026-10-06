#include "../../src/worker/settings.h"
#include "../../src/ipc/wire.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static property_text current={1,{'a'}};
static int calls,saves,fail;
static int backend(uint32_t id,const property_text *s,const property_text *k,
                   const property_text *v,property_text *out,int finish)
{
    (void)id; (void)s; (void)k; ++calls;
    if (fail && (v || finish)) return -1;
    if (v) { current=*v; ++saves; }
    else if (!finish) *out=current;
    return 0;
}
int main(void)
{
    settings_state s={0}; s.count=1;
    s.items[0].choices=2; s.items[0].numbers[1]=1;
    s.items[0].labels[0]=current;
    s.items[0].labels[1]=(property_text){1,{'b'}};
    assert(!settings_read(&s,11,backend));
    unsigned char p[24]; wire_put(p,s.revision); wire_put(p+4,1);
    wire_put(p+8,0); wire_put(p+12,1);
    int before=calls;
    assert(settings_apply(&s,22,p,16,backend)==E_STALE && calls==before);
    wire_put(p+12,99);
    assert(settings_apply(&s,11,p,16,backend)==E_REQUEST && calls==before);
    wire_put(p+12,1); wire_put(p+8,2);
    assert(settings_apply(&s,11,p,16,backend)==E_REQUEST && calls==before);
    wire_put(p+8,0);
    assert(settings_apply(&s,11,p,17,backend)==E_REQUEST && calls==before);
    assert(!settings_apply(&s,11,p,16,backend) && saves==1 && s.valid);
    assert(settings_apply(&s,11,p,16,backend)==E_STALE);
    wire_put(p,s.revision); current.data[0]='x';
    assert(settings_apply(&s,11,p,16,backend)==E_STALE && !s.valid && saves==1);
    assert(!settings_read(&s,11,backend));
    assert(current.data[0]=='x'); /* unknown value preserved */
    wire_put(p,s.revision); fail=1;
    assert(settings_apply(&s,11,p,16,backend)==E_UNCERTAIN && !s.valid);
    puts("PASS settings validation, stale revision, unknown values, uncertain save");
}
