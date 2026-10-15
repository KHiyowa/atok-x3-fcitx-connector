#ifndef ATOK_NATIVE_STORE_H
#define ATOK_NATIVE_STORE_H
#include <limits.h>
/* Native mode only: pin a private data directory and remap the legacy store.
 * This protects the file-function API, not arbitrary syscalls in vendor code. */
struct host_path { char name[PATH_MAX]; int parent; };
int host_native_store(const char *path);
int host_native_mode(void);
int host_resolve_path(struct host_path *result, const char *path, int writing);
void host_release_path(struct host_path *path);
#endif
