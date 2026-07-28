/* Handle-based record iterators that survive slab growth. */
#ifndef KEELSON_INTERNAL_CURSOR_H
#define KEELSON_INTERNAL_CURSOR_H

#include "keelson/keelson.h"
#include "session.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Cursor ownership:
 *   - The cursor stores handles (and an optional last view), never relying on
 *     a raw pointer remaining stable across slab growth.
 *   - kmrp_cursor_next rebinds via kmrp_slab_bind_view / kmrp_slab_refresh_view
 *     so returned views observe the current slab generation.
 */
struct kmrp_cursor {
    kmrp_session *session;
    kmrp_rec_kind kind;
    uint32_t      index;
    uint32_t      count;
    kmrp_handle  *handles; /* borrowed from session arrays; not owned */
    kmrp_rec_view last;
    int           has_last;
    int           closed;
};

/* Public API (also declared in keelson.h). */
kmrp_cursor *kmrp_cursor_open(kmrp_session *s, kmrp_rec_kind kind);
kmrp_status  kmrp_cursor_next(kmrp_cursor *c, kmrp_rec_view *out);
void         kmrp_cursor_close(kmrp_cursor *c);

/* Internals / helpers. */
uint32_t    kmrp_cursor_index(const kmrp_cursor *c);
kmrp_rec_kind kmrp_cursor_kind(const kmrp_cursor *c);
kmrp_status kmrp_cursor_peek(kmrp_cursor *c, kmrp_rec_view *out);
kmrp_status kmrp_cursor_rewind(kmrp_cursor *c);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_CURSOR_H */
