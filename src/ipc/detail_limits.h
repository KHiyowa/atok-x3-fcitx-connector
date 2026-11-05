#ifndef ATOK_DETAIL_LIMITS_H
#define ATOK_DETAIL_LIMITS_H

/* Connector-local safety bound, not an ATOK product maximum. The observed
 * real LE group contains ten entries; retain a bounded margin rather than
 * silently truncating or letting the wire/viewer arrays grow without bound.
 * Every layer (adapter cache, worker export, protocol decode, bridge and
 * viewer) uses this same compile-time value. */
#define ATOK_HOMONYM_MAX 20

#endif
