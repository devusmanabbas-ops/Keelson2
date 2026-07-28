#ifndef KEELSON_INTERNAL_SLAB_H
#define KEELSON_INTERNAL_SLAB_H

#include "keelson/kmrp_types.h"
#include "keelson/kmrp_err.h"

#include <stddef.h>
#include <stdint.h>

/*
 * Session slab: contiguous record arena with stable handles.
 *
 * Contract used across decoder, page cache, derived cache, and export:
 *   - kmrp_handle values remain valid until session reset/destroy.
 *   - Raw pointers from kmrp_slab_ptr()/kmrp_slab_ptr_mut() remain valid
 *     for the current slab generation. Callers that retain pointers across
 *     allocations must either use handles or observe generation changes.
 *   - Growth may relocate the backing store; generation advances on grow.
 */

typedef struct kmrp_slab_slot {
    uint32_t offset;
    uint32_t size;
    uint32_t kind;
    uint32_t id;
    uint32_t live;
} kmrp_slab_slot;

typedef struct kmrp_slab {
    uint8_t       *base;
    size_t         capacity;
    size_t         used;
    size_t         max_capacity;
    uint32_t       generation;
    kmrp_slab_slot *slots;
    uint32_t       slot_cap;
    uint32_t       slot_len;
    uint32_t       grow_count;
} kmrp_slab;

kmrp_status kmrp_slab_init(kmrp_slab *slab, size_t initial, size_t max_cap);
void        kmrp_slab_reset(kmrp_slab *slab);
void        kmrp_slab_destroy(kmrp_slab *slab);

kmrp_status kmrp_slab_alloc(kmrp_slab *slab, uint32_t kind, uint32_t id,
                            size_t size, kmrp_handle *out, void **ptr_out);
kmrp_status kmrp_slab_alloc_copy(kmrp_slab *slab, uint32_t kind, uint32_t id,
                                 const void *src, size_t size, kmrp_handle *out);

const void *kmrp_slab_ptr(const kmrp_slab *slab, kmrp_handle h);
void       *kmrp_slab_ptr_mut(kmrp_slab *slab, kmrp_handle h);
uint32_t    kmrp_slab_kind(const kmrp_slab *slab, kmrp_handle h);
uint32_t    kmrp_slab_id(const kmrp_slab *slab, kmrp_handle h);
size_t      kmrp_slab_size(const kmrp_slab *slab, kmrp_handle h);
int         kmrp_slab_handle_live(const kmrp_slab *slab, kmrp_handle h);

uint32_t    kmrp_slab_generation(const kmrp_slab *slab);
size_t      kmrp_slab_used(const kmrp_slab *slab);
size_t      kmrp_slab_capacity(const kmrp_slab *slab);
uint32_t    kmrp_slab_grow_count(const kmrp_slab *slab);

/* Bind a view from a live handle; records observed generation. */
kmrp_status kmrp_slab_bind_view(const kmrp_slab *slab, kmrp_handle h,
                                kmrp_rec_view *out);

/* Refresh a previously bound view if generation still matches. */
kmrp_status kmrp_slab_refresh_view(const kmrp_slab *slab, kmrp_rec_view *view);

#endif /* KEELSON_INTERNAL_SLAB_H */
