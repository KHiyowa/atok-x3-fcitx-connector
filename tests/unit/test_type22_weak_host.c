/* A worker binary without optional LE host type22 symbols must keep 110 safe
 * and simply refuse link-root publication. */
#define _GNU_SOURCE
#define main type22_weak_host_worker_main
#include "../../src/worker/main.c"
#undef main
#include <assert.h>

host_session *host_slot(int index)
{
    (void)index;
    return NULL;
}

int main(void)
{
    host_session session={0};
    UTFCHAR path_units[]={'x'};
    atok_text path={path_units,1};
    uint32_t id=0;
    session.id=77;
    set_notice_capability(session.id,1);
    assert(dictionary_publish_type22_root(&session,&path,&id,1,0)<0);
    assert(!session.span_link_root.valid);
    return 0;
}
