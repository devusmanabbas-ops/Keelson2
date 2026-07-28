/* Session export: text summary, worklog tables, package re-serialize. */
#ifndef KEELSON_INTERNAL_EXPORT_H
#define KEELSON_INTERNAL_EXPORT_H

#include "keelson/keelson.h"
#include "session.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kmrp_export_buf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
};

/* Growable buffer helpers (also used by package rebuild). */
kmrp_status kmrp_export_buf_reserve(kmrp_export_buf *b, size_t need);
kmrp_status kmrp_export_buf_append(kmrp_export_buf *b, const void *src,
                                   size_t n);
kmrp_status kmrp_export_buf_append_byte(kmrp_export_buf *b, uint8_t c);
kmrp_status kmrp_export_buf_printf(kmrp_export_buf *b, const char *fmt, ...);

/*
 * Resolve a worklog view for export:
 *   1. Prefer hot rec_cache lookup when present and warmed for s->epoch.
 *   2. Fall back to kmrp_slab_bind_view via the session worklog handle.
 * Hot hits return the cached view pointer without slab_refresh_view.
 */
kmrp_status kmrp_export_resolve_worklog(kmrp_session *s, uint32_t index,
                                        kmrp_rec_view *out, int *from_hot);

/* Resolve a string index through the session strtab (empty on miss). */
const char *kmrp_export_str(const kmrp_session *s, uint32_t idx, size_t *len);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_EXPORT_H */
