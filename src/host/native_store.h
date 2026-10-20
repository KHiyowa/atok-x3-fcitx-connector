#ifndef ATOK_NATIVE_STORE_H
#define ATOK_NATIVE_STORE_H
#include <limits.h>
/* Native mode only: pin a private data directory and remap the legacy store.
 * This protects the file-function API, not arbitrary syscalls in vendor code. */
struct host_path { char name[PATH_MAX]; int parent; };
int host_native_store(const char *path);
int host_native_mode(void);
/* Borrow a fresh O_CLOEXEC dup of the pinned native store root directory
 * (caller closes). Returns -1 with errno set when no store is pinned. The
 * returned fd is only a handle; the caller must still re-check owner/mode and
 * open each level with O_NOFOLLOW before reading anything. */
int host_native_store_dup(void);
int host_resolve_path(struct host_path *result, const char *path, int writing);
void host_release_path(struct host_path *path);
#endif
