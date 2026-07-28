#include "page_cache.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static uint32_t page_ceil_div(size_t len, uint32_t page_size)
{
    if (page_size == 0u)
        return 0u;
    return (uint32_t)((len + (size_t)page_size - 1u) / (size_t)page_size);
}

static int slot_stale(const kmrp_page_cache *c, const kmrp_page_slot *s)
{
    if (!s->live)
        return 0;
    if (s->bound_epoch != c->package_epoch)
        return 1;
    if (s->bound_slab_gen != c->slab_generation)
        return 1;
    return 0;
}

static void clear_slot(kmrp_page_cache *c, kmrp_page_slot *s)
{
    if (!s->live)
        return;
    memset(s, 0, sizeof(*s));
    if (c->live_count)
        c->live_count -= 1u;
}

static kmrp_page_slot *find_page(kmrp_page_cache *c, uint32_t page_index)
{
    uint32_t i;
    for (i = 0; i < c->cap; i++) {
        if (c->slots[i].live && c->slots[i].page_index == page_index)
            return &c->slots[i];
    }
    return NULL;
}

static kmrp_page_slot *find_free(kmrp_page_cache *c)
{
    uint32_t i;
    for (i = 0; i < c->cap; i++) {
        if (!c->slots[i].live)
            return &c->slots[i];
    }
    return NULL;
}

static kmrp_status evict_one(kmrp_page_cache *c)
{
    uint32_t i;
    uint32_t best = UINT32_MAX;
    uint32_t best_tick = UINT32_MAX;
    kmrp_page_slot *s;

    for (i = 0; i < c->cap; i++) {
        s = &c->slots[i];
        if (!s->live)
            continue;
        if (s->pin_count != 0u)
            continue;
        if (s->lru_tick < best_tick) {
            best_tick = s->lru_tick;
            best = i;
        }
    }
    if (best == UINT32_MAX)
        return KMRP_ERR_FULL;

    clear_slot(c, &c->slots[best]);
    c->evictions += 1u;
    return KMRP_OK;
}

static kmrp_status materialize_page(kmrp_page_cache *c, uint32_t page_index,
                                    kmrp_page_slot **out)
{
    kmrp_page_slot *s;
    size_t off;
    size_t len;

    if (!c->bound || !c->pkg)
        return KMRP_ERR_STATE;
    if (page_index >= c->page_total)
        return KMRP_ERR_RANGE;

    s = find_page(c, page_index);
    if (s) {
        if (slot_stale(c, s)) {
            /* Drop stale pin/window; do not return relocated package bytes. */
            c->stale_drops += 1u;
            clear_slot(c, s);
            s = NULL;
        } else {
            s->lru_tick = ++c->tick;
            c->hits += 1u;
            *out = s;
            return KMRP_OK;
        }
    }

    c->misses += 1u;

    if (c->live_count >= c->cap) {
        kmrp_status st = evict_one(c);
        if (st != KMRP_OK)
            return st;
    }

    s = find_free(c);
    if (!s)
        return KMRP_ERR_FULL;

    off = (size_t)page_index * (size_t)c->page_size;
    if (off >= c->pkg_len)
        return KMRP_ERR_RANGE;
    len = c->page_size;
    if (off + len > c->pkg_len)
        len = c->pkg_len - off;

    s->page_index = page_index;
    s->pin_count = 0u;
    s->lru_tick = ++c->tick;
    s->live = 1u;
    s->bound_epoch = c->package_epoch;
    s->bound_slab_gen = c->slab_generation;
    s->data = c->pkg + off;
    s->len = len;
    c->live_count += 1u;
    *out = s;
    return KMRP_OK;
}

kmrp_page_cache *kmrp_page_cache_create(uint32_t pages, uint32_t page_size)
{
    kmrp_page_cache *c;

    if (pages == 0u)
        pages = 8u;
    if (page_size < 256u)
        page_size = 256u;
    if (page_size > (1u << 20))
        page_size = (1u << 20);

    c = (kmrp_page_cache *)calloc(1, sizeof(*c));
    if (!c)
        return NULL;
    c->slots = (kmrp_page_slot *)calloc(pages, sizeof(*c->slots));
    if (!c->slots) {
        free(c);
        return NULL;
    }
    c->cap = pages;
    c->page_size = page_size;
    c->tick = 1u;
    return c;
}

void kmrp_page_cache_destroy(kmrp_page_cache *c)
{
    if (!c)
        return;
    free(c->slots);
    memset(c, 0, sizeof(*c));
    free(c);
}

void kmrp_page_cache_reset(kmrp_page_cache *c)
{
    uint32_t i;
    if (!c)
        return;
    for (i = 0; i < c->cap; i++)
        memset(&c->slots[i], 0, sizeof(c->slots[i]));
    c->live_count = 0u;
    c->tick = 1u;
    c->hits = 0u;
    c->misses = 0u;
    c->evictions = 0u;
    c->stale_drops = 0u;
    c->pkg = NULL;
    c->pkg_len = 0;
    c->package_epoch = 0u;
    c->slab_generation = 0u;
    c->page_total = 0u;
    c->bound = 0;
}

kmrp_status kmrp_page_cache_bind(kmrp_page_cache *c, const uint8_t *pkg,
                                 size_t pkg_len, uint32_t package_epoch,
                                 uint32_t slab_generation)
{
    uint32_t i;
    if (!c)
        return KMRP_ERR_STATE;
    if (!pkg && pkg_len != 0)
        return KMRP_ERR_RANGE;

    /* Rebind invalidates every borrowed window into the previous package. */
    for (i = 0; i < c->cap; i++)
        memset(&c->slots[i], 0, sizeof(c->slots[i]));
    c->live_count = 0u;

    c->pkg = pkg;
    c->pkg_len = pkg_len;
    c->package_epoch = package_epoch;
    c->slab_generation = slab_generation ? slab_generation : 1u;
    c->page_total = page_ceil_div(pkg_len, c->page_size);
    c->bound = pkg != NULL;
    return KMRP_OK;
}

void kmrp_page_cache_note_generation(kmrp_page_cache *c, uint32_t package_epoch,
                                     uint32_t slab_generation)
{
    if (!c)
        return;
    c->package_epoch = package_epoch;
    c->slab_generation = slab_generation ? slab_generation : 1u;
}

uint32_t kmrp_page_cache_drop_stale(kmrp_page_cache *c)
{
    uint32_t i;
    uint32_t n = 0u;
    if (!c)
        return 0u;
    for (i = 0; i < c->cap; i++) {
        if (c->slots[i].live && slot_stale(c, &c->slots[i])) {
            clear_slot(c, &c->slots[i]);
            n += 1u;
            c->stale_drops += 1u;
        }
    }
    return n;
}

kmrp_status kmrp_page_cache_pin(kmrp_page_cache *c, uint32_t page_index,
                                const uint8_t **out, size_t *len)
{
    kmrp_page_slot *s = NULL;
    kmrp_status st;

    if (!c || !out)
        return KMRP_ERR_STATE;

    /* Always reconcile generation before handing out a pin. */
    (void)kmrp_page_cache_drop_stale(c);

    st = materialize_page(c, page_index, &s);
    if (st != KMRP_OK)
        return st;
    if (slot_stale(c, s)) {
        clear_slot(c, s);
        c->stale_drops += 1u;
        return KMRP_ERR_AGAIN;
    }

    s->pin_count += 1u;
    *out = s->data;
    if (len)
        *len = s->len;
    return KMRP_OK;
}

kmrp_status kmrp_page_cache_release(kmrp_page_cache *c, uint32_t page_index)
{
    kmrp_page_slot *s;
    if (!c)
        return KMRP_ERR_STATE;
    s = find_page(c, page_index);
    if (!s)
        return KMRP_ERR_NOTFOUND;
    if (slot_stale(c, s)) {
        clear_slot(c, s);
        c->stale_drops += 1u;
        return KMRP_ERR_AGAIN;
    }
    if (s->pin_count == 0u)
        return KMRP_ERR_STATE;
    s->pin_count -= 1u;
    return KMRP_OK;
}

kmrp_status kmrp_page_cache_get(kmrp_page_cache *c, uint32_t page_index,
                                const uint8_t **out, size_t *len)
{
    kmrp_page_slot *s = NULL;
    kmrp_status st;

    if (!c || !out)
        return KMRP_ERR_STATE;

    (void)kmrp_page_cache_drop_stale(c);

    st = materialize_page(c, page_index, &s);
    if (st != KMRP_OK)
        return st;
    if (slot_stale(c, s)) {
        clear_slot(c, s);
        c->stale_drops += 1u;
        return KMRP_ERR_AGAIN;
    }

    *out = s->data;
    if (len)
        *len = s->len;
    return KMRP_OK;
}

uint32_t kmrp_page_cache_page_for_offset(const kmrp_page_cache *c, size_t off)
{
    if (!c || c->page_size == 0u)
        return 0u;
    return (uint32_t)(off / (size_t)c->page_size);
}

uint32_t kmrp_page_cache_page_count(const kmrp_page_cache *c)
{
    return c ? c->page_total : 0u;
}

uint32_t kmrp_page_cache_hits(const kmrp_page_cache *c)
{
    return c ? c->hits : 0u;
}

uint32_t kmrp_page_cache_misses(const kmrp_page_cache *c)
{
    return c ? c->misses : 0u;
}

uint32_t kmrp_page_cache_evictions(const kmrp_page_cache *c)
{
    return c ? c->evictions : 0u;
}

uint32_t kmrp_page_cache_pinned(const kmrp_page_cache *c)
{
    uint32_t i;
    uint32_t n = 0u;
    if (!c)
        return 0u;
    for (i = 0; i < c->cap; i++) {
        if (c->slots[i].live && c->slots[i].pin_count)
            n += 1u;
    }
    return n;
}
