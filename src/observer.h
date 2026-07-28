/* Thin helpers around session observer emit. */
#ifndef KEELSON_INTERNAL_OBSERVER_H
#define KEELSON_INTERNAL_OBSERVER_H

#include "keelson/keelson.h"
#include "session.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int  kmrp_observer_enabled(const kmrp_session *s);
void kmrp_observer_emit(kmrp_session *s, kmrp_event ev, uint32_t a, uint32_t b);

/* Convenience wrappers for common events. */
void kmrp_observer_open(kmrp_session *s, uint32_t package_len);
void kmrp_observer_close(kmrp_session *s);
void kmrp_observer_export(kmrp_session *s, uint32_t kind, uint32_t bytes);
void kmrp_observer_recover(kmrp_session *s, uint32_t tags, uint32_t records);
void kmrp_observer_cache_evict(kmrp_session *s, uint32_t count);
void kmrp_observer_slab_grow(kmrp_session *s, uint32_t generation);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_OBSERVER_H */
