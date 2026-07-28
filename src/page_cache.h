/* Fixed-size page LRU over package byte windows. */
#ifndef KEELSON_INTERNAL_PAGE_CACHE_H
#define KEELSON_INTERNAL_PAGE_CACHE_H

#include "keelson/kmrp_err.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Page cache ownership:
 *   - Cached page pointers borrow into the currently bound package buffer.
 *   - Entries also record the slab generation observed at bind/insert time.
 *   - pin/get MUST drop any entry whose package epoch or slab generation no
 *     longer matches the cache's live values (stale pins are cleared).
 *   - Handles into the session slab remain valid across growth; these raw
 *     package windows do not. Callers must re-bind after reopen or replace.
 */
typedef struct kmrp_page_slot {
    uint32_t       page_index;
    uint32_t       pin_count;
    uint32_t       lru_tick;
    uint32_t       live;
    uint32_t       bound_epoch;
    uint32_t       bound_slab_gen;
    const uint8_t *data;
    size_t         len;
} kmrp_page_slot;

typedef struct kmrp_page_cache {
    kmrp_page_slot *slots;
    uint32_t        cap;
    uint32_t        page_size;
    uint32_t        tick;
    uint32_t        live_count;
    uint32_t        hits;
    uint32_t        misses;
    uint32_t        evictions;
    uint32_t        stale_drops;

    const uint8_t  *pkg;
    size_t          pkg_len;
    uint32_t        package_epoch;
    uint32_t        slab_generation;
    uint32_t        page_total; /* ceil(pkg_len / page_size) when bound */
    int             bound;
} kmrp_page_cache;

kmrp_page_cache *kmrp_page_cache_create(uint32_t pages, uint32_t page_size);
void             kmrp_page_cache_destroy(kmrp_page_cache *c);
void             kmrp_page_cache_reset(kmrp_page_cache *c);

/* Attach package bytes and the live epoch/generation contract. */
kmrp_status kmrp_page_cache_bind(kmrp_page_cache *c, const uint8_t *pkg,
                                 size_t pkg_len, uint32_t package_epoch,
                                 uint32_t slab_generation);

/* Update live generation tracking; does not scan slots until next pin/get. */
void kmrp_page_cache_note_generation(kmrp_page_cache *c, uint32_t package_epoch,
                                     uint32_t slab_generation);

/* Drop slots that no longer match live epoch/generation. */
uint32_t kmrp_page_cache_drop_stale(kmrp_page_cache *c);

kmrp_status kmrp_page_cache_pin(kmrp_page_cache *c, uint32_t page_index,
                                const uint8_t **out, size_t *len);
kmrp_status kmrp_page_cache_release(kmrp_page_cache *c, uint32_t page_index);
kmrp_status kmrp_page_cache_get(kmrp_page_cache *c, uint32_t page_index,
                                const uint8_t **out, size_t *len);

/* Convenience: map a byte offset to its page index. */
uint32_t kmrp_page_cache_page_for_offset(const kmrp_page_cache *c, size_t off);
uint32_t kmrp_page_cache_page_count(const kmrp_page_cache *c);

uint32_t kmrp_page_cache_hits(const kmrp_page_cache *c);
uint32_t kmrp_page_cache_misses(const kmrp_page_cache *c);
uint32_t kmrp_page_cache_evictions(const kmrp_page_cache *c);
uint32_t kmrp_page_cache_pinned(const kmrp_page_cache *c);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_PAGE_CACHE_H */
