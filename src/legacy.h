/* Version-1 package migration into the in-memory v2 representation. */
#ifndef KEELSON_INTERNAL_LEGACY_H
#define KEELSON_INTERNAL_LEGACY_H

#include "keelson/keelson.h"
#include "session.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* v1 worklog wire size: no EXTN payload off/len fields. */
#define KMRP_WIRE_WORKLOG_V1 40u

/*
 * Decode a single legacy worklog row into the current kmrp_worklog layout.
 * Missing EXTN fields are zeroed.
 */
kmrp_status kmrp_legacy_decode_worklog_v1(kmrp_endian e, const uint8_t *src,
                                          size_t len, kmrp_worklog *out);

/*
 * Normalize a session opened from a version-1 package:
 *   - re-decode WLOG rows with v1 packing when the on-wire size matches
 *   - zero EXTN linkage fields when EXTN is absent
 *   - clear s->legacy and mark schema as current in-memory
 */
kmrp_status kmrp_legacy_migrate(kmrp_session *s);

/* Public wrapper (keelson.h). */
kmrp_status kmrp_migrate_legacy(kmrp_session *s);

int kmrp_legacy_session_needs_migrate(const kmrp_session *s);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_LEGACY_H */
