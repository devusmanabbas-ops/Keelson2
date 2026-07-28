#include "slab.h"

#include "util.h"

#include <stdlib.h>
#include <string.h>

static kmrp_status kmrp_slab_grow(kmrp_slab *slab, size_t need_total)
{
    size_t new_cap;
    uint8_t *nb;

    if (!slab)
        return KMRP_ERR_STATE;
    if (need_total > slab->max_capacity)
        return KMRP_ERR_FULL;

    new_cap = slab->capacity ? slab->capacity : 256u;
    while (new_cap < need_total) {
        if (new_cap > slab->max_capacity / 2u)
            new_cap = slab->max_capacity;
        else
            new_cap *= 2u;
        if (new_cap < need_total && new_cap == slab->max_capacity)
            return KMRP_ERR_FULL;
    }

    nb = (uint8_t *)realloc(slab->base, new_cap);
    if (!nb)
        return KMRP_ERR_NOMEM;

    /*
     * Relocation invalidates every raw interior pointer into the old base.
     * Generation advances so handle-based accessors can detect staleness.
     * Borrowers that cached raw pointers must drop or refresh them.
     */
    slab->base = nb;
    slab->capacity = new_cap;
    slab->generation += 1u;
    if (slab->generation == 0u)
        slab->generation = 1u;
    slab->grow_count += 1u;
    return KMRP_OK;
}

static kmrp_status kmrp_slab_ensure_slots(kmrp_slab *slab, uint32_t need)
{
    uint32_t ncap;
    kmrp_slab_slot *ns;

    if (need <= slab->slot_cap)
        return KMRP_OK;
    ncap = slab->slot_cap ? slab->slot_cap : 32u;
    while (ncap < need) {
        if (ncap > 0x7fffffffu / 2u)
            return KMRP_ERR_FULL;
        ncap *= 2u;
    }
    ns = (kmrp_slab_slot *)realloc(slab->slots, (size_t)ncap * sizeof(*ns));
    if (!ns)
        return KMRP_ERR_NOMEM;
    if (ncap > slab->slot_cap)
        memset(ns + slab->slot_cap, 0, (size_t)(ncap - slab->slot_cap) * sizeof(*ns));
    slab->slots = ns;
    slab->slot_cap = ncap;
    return KMRP_OK;
}

kmrp_status kmrp_slab_init(kmrp_slab *slab, size_t initial, size_t max_cap)
{
    if (!slab)
        return KMRP_ERR_STATE;
    memset(slab, 0, sizeof(*slab));
    if (initial < 256u)
        initial = 256u;
    if (max_cap < initial)
        max_cap = initial;
    slab->base = (uint8_t *)malloc(initial);
    if (!slab->base)
        return KMRP_ERR_NOMEM;
    slab->capacity = initial;
    slab->max_capacity = max_cap;
    slab->used = 0;
    slab->generation = 1u;
    slab->slot_cap = 0;
    slab->slot_len = 0;
    slab->slots = NULL;
    slab->grow_count = 0;
    return KMRP_OK;
}

void kmrp_slab_reset(kmrp_slab *slab)
{
    uint32_t i;
    if (!slab)
        return;
    slab->used = 0;
    for (i = 0; i < slab->slot_len; i++)
        slab->slots[i].live = 0;
    slab->slot_len = 0;
    slab->generation += 1u;
    if (slab->generation == 0u)
        slab->generation = 1u;
}

void kmrp_slab_destroy(kmrp_slab *slab)
{
    if (!slab)
        return;
    free(slab->base);
    free(slab->slots);
    memset(slab, 0, sizeof(*slab));
}

kmrp_status kmrp_slab_alloc(kmrp_slab *slab, uint32_t kind, uint32_t id,
                            size_t size, kmrp_handle *out, void **ptr_out)
{
    size_t aligned;
    size_t need;
    kmrp_status st;
    uint32_t slot;

    if (!slab || !out)
        return KMRP_ERR_STATE;
    if (size == 0 || size > 0x00ffffffu)
        return KMRP_ERR_RANGE;

    aligned = kmrp_align_up(size, 8u);
    need = slab->used + aligned;
    if (need > slab->capacity) {
        st = kmrp_slab_grow(slab, need);
        if (st != KMRP_OK)
            return st;
    }

    st = kmrp_slab_ensure_slots(slab, slab->slot_len + 1u);
    if (st != KMRP_OK)
        return st;

    slot = slab->slot_len++;
    slab->slots[slot].offset = (uint32_t)slab->used;
    slab->slots[slot].size = (uint32_t)size;
    slab->slots[slot].kind = kind;
    slab->slots[slot].id = id;
    slab->slots[slot].live = 1u;

    if (ptr_out)
        *ptr_out = slab->base + slab->used;
    memset(slab->base + slab->used, 0, aligned);
    slab->used += aligned;

    out->slot = slot + 1u; /* 1-based */
    out->generation = slab->generation;
    return KMRP_OK;
}

kmrp_status kmrp_slab_alloc_copy(kmrp_slab *slab, uint32_t kind, uint32_t id,
                                 const void *src, size_t size, kmrp_handle *out)
{
    void *dst = NULL;
    kmrp_status st = kmrp_slab_alloc(slab, kind, id, size, out, &dst);
    if (st != KMRP_OK)
        return st;
    if (src && size)
        memcpy(dst, src, size);
    return KMRP_OK;
}

static int kmrp_slab_slot_ok(const kmrp_slab *slab, kmrp_handle h)
{
    uint32_t idx;
    if (!slab || h.slot == 0u)
        return 0;
    idx = h.slot - 1u;
    if (idx >= slab->slot_len)
        return 0;
    if (!slab->slots[idx].live)
        return 0;
    /* Handle generation records allocation-time generation; live slots remain
     * addressable via handle after growth because offsets are stable. */
    return 1;
}

const void *kmrp_slab_ptr(const kmrp_slab *slab, kmrp_handle h)
{
    uint32_t idx;
    if (!kmrp_slab_slot_ok(slab, h))
        return NULL;
    idx = h.slot - 1u;
    return slab->base + slab->slots[idx].offset;
}

void *kmrp_slab_ptr_mut(kmrp_slab *slab, kmrp_handle h)
{
    return (void *)kmrp_slab_ptr(slab, h);
}

uint32_t kmrp_slab_kind(const kmrp_slab *slab, kmrp_handle h)
{
    if (!kmrp_slab_slot_ok(slab, h))
        return 0;
    return slab->slots[h.slot - 1u].kind;
}

uint32_t kmrp_slab_id(const kmrp_slab *slab, kmrp_handle h)
{
    if (!kmrp_slab_slot_ok(slab, h))
        return 0;
    return slab->slots[h.slot - 1u].id;
}

size_t kmrp_slab_size(const kmrp_slab *slab, kmrp_handle h)
{
    if (!kmrp_slab_slot_ok(slab, h))
        return 0;
    return slab->slots[h.slot - 1u].size;
}

int kmrp_slab_handle_live(const kmrp_slab *slab, kmrp_handle h)
{
    return kmrp_slab_slot_ok(slab, h);
}

uint32_t kmrp_slab_generation(const kmrp_slab *slab)
{
    return slab ? slab->generation : 0u;
}

size_t kmrp_slab_used(const kmrp_slab *slab)
{
    return slab ? slab->used : 0u;
}

size_t kmrp_slab_capacity(const kmrp_slab *slab)
{
    return slab ? slab->capacity : 0u;
}

uint32_t kmrp_slab_grow_count(const kmrp_slab *slab)
{
    return slab ? slab->grow_count : 0u;
}

kmrp_status kmrp_slab_bind_view(const kmrp_slab *slab, kmrp_handle h,
                                kmrp_rec_view *out)
{
    const void *p;
    if (!out)
        return KMRP_ERR_STATE;
    p = kmrp_slab_ptr(slab, h);
    if (!p)
        return KMRP_ERR_NOTFOUND;
    out->kind = (kmrp_rec_kind)kmrp_slab_kind(slab, h);
    out->id = kmrp_slab_id(slab, h);
    out->generation = kmrp_slab_generation(slab);
    out->data = p;
    out->size = kmrp_slab_size(slab, h);
    out->handle = h;
    return KMRP_OK;
}

kmrp_status kmrp_slab_refresh_view(const kmrp_slab *slab, kmrp_rec_view *view)
{
    const void *p;
    if (!slab || !view)
        return KMRP_ERR_STATE;
    if (view->generation != kmrp_slab_generation(slab)) {
        p = kmrp_slab_ptr(slab, view->handle);
        if (!p)
            return KMRP_ERR_NOTFOUND;
        view->data = p;
        view->generation = kmrp_slab_generation(slab);
        view->size = kmrp_slab_size(slab, view->handle);
        view->kind = (kmrp_rec_kind)kmrp_slab_kind(slab, view->handle);
        view->id = kmrp_slab_id(slab, view->handle);
    }
    return KMRP_OK;
}
