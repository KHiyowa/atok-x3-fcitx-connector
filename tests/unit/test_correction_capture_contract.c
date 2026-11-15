/* Host-only correction capture must reject an uninitialized transaction.
 * This is a compile-time RED until the correction capture API is introduced. */
#include "../../src/host/le_host.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    host_correction_capture capture={0};
    assert(host_correction_capture_begin(NULL,&capture)<0);
    assert(host_correction_verify(NULL,&capture,0)==HOST_CORRECTION_ERROR);
    host_correction_clear(&capture);
    host_correction_clear(&capture);
    puts("PASS correction capture uninitialized contract");
    return 0;
}
