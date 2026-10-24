#ifndef ATOK_ELECTRONIC_TITLE_H
#define ATOK_ELECTRONIC_TITLE_H

#include <stddef.h>
#include "atok_adapter.h"

/* Read the display name from a known read-only system dictionary header.
 *
 * The LE notification may omit a display name for a slot whose path is valid.
 * The DRT header carries the formal CP932 name in bytes [64,128), so a name can
 * be recovered from the installed read-only asset without inventing one and
 * without trusting the unverified numeric version marker.
 *
 * decode: header must point at at least 128 bytes. Exactly the first 128 bytes
 * are inspected. Returns 1 and an owned UTF-16 title on success; returns 0 and
 * leaves *out empty on any rejection. The caller must pass an empty *out.
 *
 * read: accepts a validated absolute UTF-16 path supplied by registered LE
 * metadata. Relative paths, empty/dot/dot-dot components, malformed Unicode,
 * NUL/control characters, and symlink components are rejected. Every path
 * component is opened with O_NOFOLLOW; the leaf must be a regular file of at
 * least 128 bytes. Only those 128 bytes are read. Returns 1/0 and never treats
 * failure as fatal.
 *
 * Neither function logs or exposes file names, titles, bodies or raw bytes.
 */
int atok_electronic_title_decode(const unsigned char *header,size_t n,atok_text *out);
int atok_electronic_title_read(const atok_text *path,atok_text *out);

#endif
