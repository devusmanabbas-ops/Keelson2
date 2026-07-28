/* Derived record view cache for hot lookup / export paths. */
#ifndef KEELSON_INTERNAL_REC_CACHE_H
#define KEELSON_INTERNAL_REC_CACHE_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Record view cache ownership:
 *   - Entries store kmrp_rec_view by value, including the raw data pointer.
 *   - That pointer is valid only for the slab generation recorded in
 *     view.generation. Ordinary lookup always compares against the caller's
 *     current_slab_gen and clears mismatches.
 *   - Hot entries are an intentional fast path for export: when entry.hot is
 *     set and cache->hot_epoch equals the session epoch, lookup_hot returns
 *     the stored view without a slab-generation check. Hot views are assumed
 *     stable for that session epoch; callers must clear_hot or bump the
 *     session epoch when slab storage relocates. This module does not hook
 *     slab growth — session layer owns that invalidation policy.
 */
typedef struct kmrp_rec_cache_ent {
    uint32_t     key_kind;
    uint32_t     key_id;
    kmrp_rec_view view; /* may hold raw data pointer */
    uint32_t     lru_tick;
    int          live;
    int          hot; /* hot entries skip generation check on lookup_hot */
} kmrp_rec_cache_ent;

struct kmrp_rec_cache {
    kmrp_rec_cache_ent *ents;
    uint32_t            cap;
    uint32_t            len;
    uint32_t            tick;
    uint32_t            hits;
    uint32_t            misses;
    uint32_t            evictions;
    uint32_t            hot_epoch; /* session epoch when hot set was warmed */
};

typedef struct kmrp_rec_cache kmrp_rec_cache;

kmrp_rec_cache *kmrp_rec_cache_create(uint32_t cap);
void            kmrp_rec_cache_destroy(kmrp_rec_cache *c);
void            kmrp_rec_cache_reset(kmrp_rec_cache *c);

kmrp_status kmrp_rec_cache_put(kmrp_rec_cache *c, const kmrp_rec_view *view);

kmrp_status kmrp_rec_cache_lookup(kmrp_rec_cache *c, uint32_t kind, uint32_t id,
                                  uint32_t current_slab_gen,
                                  kmrp_rec_view *out);

kmrp_status kmrp_rec_cache_lookup_hot(kmrp_rec_cache *c, uint32_t kind,
                                      uint32_t id, uint32_t session_epoch,
                                      uint32_t current_slab_gen,
                                      kmrp_rec_view *out);

void kmrp_rec_cache_mark_hot_all(kmrp_rec_cache *c, uint32_t session_epoch);
void kmrp_rec_cache_clear_hot(kmrp_rec_cache *c);
void kmrp_rec_cache_invalidate(kmrp_rec_cache *c);

uint32_t kmrp_rec_cache_hits(const kmrp_rec_cache *c);
uint32_t kmrp_rec_cache_misses(const kmrp_rec_cache *c);
uint32_t kmrp_rec_cache_evictions(const kmrp_rec_cache *c);
uint32_t kmrp_rec_cache_live_count(const kmrp_rec_cache *c);
uint32_t kmrp_rec_cache_hot_count(const kmrp_rec_cache *c);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_REC_CACHE_H */
