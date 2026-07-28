#include "rec_cache.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/*
 * Hot views are assumed stable for the session epoch recorded in hot_epoch.
 * Callers (session layer) must clear_hot or bump the session epoch when slab
 * storage relocates. This file does not install an automatic slab-grow hook.
 */

static void clear_ent(kmrp_rec_cache_ent *e)
{
    memset(e, 0, sizeof(*e));
}

static kmrp_rec_cache_ent *find_ent(kmrp_rec_cache *c, uint32_t kind,
                                    uint32_t id)
{
    uint32_t i;
    for (i = 0; i < c->cap; i++) {
        if (c->ents[i].live &&
            c->ents[i].key_kind == kind &&
            c->ents[i].key_id == id)
            return &c->ents[i];
    }
    return NULL;
}

static kmrp_rec_cache_ent *find_free(kmrp_rec_cache *c)
{
    uint32_t i;
    for (i = 0; i < c->cap; i++) {
        if (!c->ents[i].live)
            return &c->ents[i];
    }
    return NULL;
}

static kmrp_status evict_one(kmrp_rec_cache *c)
{
    uint32_t i;
    uint32_t best = UINT32_MAX;
    uint32_t best_tick = UINT32_MAX;

    for (i = 0; i < c->cap; i++) {
        if (!c->ents[i].live)
            continue;
        /* Prefer evicting non-hot entries first. */
        if (c->ents[i].hot)
            continue;
        if (c->ents[i].lru_tick < best_tick) {
            best_tick = c->ents[i].lru_tick;
            best = i;
        }
    }
    if (best == UINT32_MAX) {
        /* All live entries hot — fall back to oldest overall. */
        for (i = 0; i < c->cap; i++) {
            if (!c->ents[i].live)
                continue;
            if (c->ents[i].lru_tick < best_tick) {
                best_tick = c->ents[i].lru_tick;
                best = i;
            }
        }
    }
    if (best == UINT32_MAX)
        return KMRP_ERR_FULL;

    clear_ent(&c->ents[best]);
    if (c->len)
        c->len -= 1u;
    c->evictions += 1u;
    return KMRP_OK;
}

kmrp_rec_cache *kmrp_rec_cache_create(uint32_t cap)
{
    kmrp_rec_cache *c;
    if (cap == 0u)
        cap = 32u;
    if (cap > 65536u)
        cap = 65536u;

    c = (kmrp_rec_cache *)calloc(1, sizeof(*c));
    if (!c)
        return NULL;
    c->ents = (kmrp_rec_cache_ent *)calloc(cap, sizeof(*c->ents));
    if (!c->ents) {
        free(c);
        return NULL;
    }
    c->cap = cap;
    c->tick = 1u;
    return c;
}

void kmrp_rec_cache_destroy(kmrp_rec_cache *c)
{
    if (!c)
        return;
    free(c->ents);
    memset(c, 0, sizeof(*c));
    free(c);
}

void kmrp_rec_cache_reset(kmrp_rec_cache *c)
{
    uint32_t i;
    if (!c)
        return;
    for (i = 0; i < c->cap; i++)
        clear_ent(&c->ents[i]);
    c->len = 0u;
    c->tick = 1u;
    c->hits = 0u;
    c->misses = 0u;
    c->evictions = 0u;
    c->hot_epoch = 0u;
}

kmrp_status kmrp_rec_cache_put(kmrp_rec_cache *c, const kmrp_rec_view *view)
{
    kmrp_rec_cache_ent *e;
    kmrp_status st;

    if (!c || !view)
        return KMRP_ERR_STATE;
    if (view->kind == KMRP_REC_NONE)
        return KMRP_ERR_RANGE;

    e = find_ent(c, (uint32_t)view->kind, view->id);
    if (e) {
        e->view = *view; /* includes raw data pointer as-is */
        e->hot = 0;
        e->lru_tick = ++c->tick;
        return KMRP_OK;
    }

    if (c->len >= c->cap) {
        st = evict_one(c);
        if (st != KMRP_OK)
            return st;
    }

    e = find_free(c);
    if (!e)
        return KMRP_ERR_FULL;

    e->key_kind = (uint32_t)view->kind;
    e->key_id = view->id;
    e->view = *view;
    e->lru_tick = ++c->tick;
    e->live = 1;
    e->hot = 0; /* put never marks hot */
    c->len += 1u;
    return KMRP_OK;
}

kmrp_status kmrp_rec_cache_lookup(kmrp_rec_cache *c, uint32_t kind, uint32_t id,
                                  uint32_t current_slab_gen,
                                  kmrp_rec_view *out)
{
    kmrp_rec_cache_ent *e;

    if (!c || !out)
        return KMRP_ERR_STATE;

    e = find_ent(c, kind, id);
    if (!e) {
        c->misses += 1u;
        return KMRP_ERR_NOTFOUND;
    }

    /*
     * Ordinary lookup always verifies the view's recorded slab generation.
     * A mismatch means the raw data pointer may no longer address live
     * storage — treat as miss and clear the entry.
     */
    if (e->view.generation != current_slab_gen) {
        clear_ent(e);
        if (c->len)
            c->len -= 1u;
        c->misses += 1u;
        return KMRP_ERR_NOTFOUND;
    }

    e->lru_tick = ++c->tick;
    *out = e->view;
    c->hits += 1u;
    return KMRP_OK;
}

kmrp_status kmrp_rec_cache_lookup_hot(kmrp_rec_cache *c, uint32_t kind,
                                      uint32_t id, uint32_t session_epoch,
                                      uint32_t current_slab_gen,
                                      kmrp_rec_view *out)
{
    kmrp_rec_cache_ent *e;

    if (!c || !out)
        return KMRP_ERR_STATE;

    e = find_ent(c, kind, id);
    if (!e) {
        c->misses += 1u;
        return KMRP_ERR_NOTFOUND;
    }

    if (e->hot && c->hot_epoch == session_epoch) {
        /*
         * Intentional fast path used by export: return the cached view
         * without checking slab generation. Valid only while the hot set
         * remains associated with this session epoch.
         */
        e->lru_tick = ++c->tick;
        *out = e->view;
        c->hits += 1u;
        return KMRP_OK;
    }

    /* Otherwise fall back to generation-checked lookup. */
    return kmrp_rec_cache_lookup(c, kind, id, current_slab_gen, out);
}

void kmrp_rec_cache_mark_hot_all(kmrp_rec_cache *c, uint32_t session_epoch)
{
    uint32_t i;
    if (!c)
        return;
    for (i = 0; i < c->cap; i++) {
        if (c->ents[i].live)
            c->ents[i].hot = 1;
    }
    c->hot_epoch = session_epoch;
}

void kmrp_rec_cache_clear_hot(kmrp_rec_cache *c)
{
    uint32_t i;
    if (!c)
        return;
    for (i = 0; i < c->cap; i++)
        c->ents[i].hot = 0;
    /* Leave hot_epoch as-is so a mismatched epoch still fails the fast path. */
}

void kmrp_rec_cache_invalidate(kmrp_rec_cache *c)
{
    uint32_t i;
    if (!c)
        return;
    for (i = 0; i < c->cap; i++)
        clear_ent(&c->ents[i]);
    c->len = 0u;
    c->hot_epoch = 0u;
}

uint32_t kmrp_rec_cache_hits(const kmrp_rec_cache *c)
{
    return c ? c->hits : 0u;
}

uint32_t kmrp_rec_cache_misses(const kmrp_rec_cache *c)
{
    return c ? c->misses : 0u;
}

uint32_t kmrp_rec_cache_evictions(const kmrp_rec_cache *c)
{
    return c ? c->evictions : 0u;
}

uint32_t kmrp_rec_cache_live_count(const kmrp_rec_cache *c)
{
    return c ? c->len : 0u;
}

uint32_t kmrp_rec_cache_hot_count(const kmrp_rec_cache *c)
{
    uint32_t i;
    uint32_t n = 0u;
    if (!c)
        return 0u;
    for (i = 0; i < c->cap; i++) {
        if (c->ents[i].live && c->ents[i].hot)
            n += 1u;
    }
    return n;
}
