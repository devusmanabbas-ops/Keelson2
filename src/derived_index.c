#include "derived_index.h"

#include "slab.h"

#include <stdlib.h>
#include <string.h>

static uint32_t next_pow2(uint32_t n)
{
    uint32_t c = 8u;
    if (n < 8u)
        return 8u;
    while (c < n) {
        if (c > 0x80000000u)
            return 0u;
        c <<= 1;
    }
    return c;
}

static void id_map_clear(kmrp_id_map *m)
{
    if (!m)
        return;
    free(m->ents);
    memset(m, 0, sizeof(*m));
}

static kmrp_status id_map_init(kmrp_id_map *m, uint32_t hint)
{
    uint32_t cap = next_pow2(hint * 2u + 8u);
    if (!cap)
        return KMRP_ERR_FULL;
    m->ents = (kmrp_id_map_ent *)calloc(cap, sizeof(*m->ents));
    if (!m->ents)
        return KMRP_ERR_NOMEM;
    m->cap = cap;
    m->mask = cap - 1u;
    m->len = 0u;
    return KMRP_OK;
}

static uint32_t mix_id(uint32_t id)
{
    id ^= id >> 16;
    id *= 0x7feb352du;
    id ^= id >> 15;
    id *= 0x846ca68bu;
    id ^= id >> 16;
    return id;
}

static kmrp_status id_map_put(kmrp_id_map *m, uint32_t id, kmrp_handle h,
                              uint32_t *collisions)
{
    uint32_t i;
    uint32_t start;
    uint32_t steps = 0u;

    if (!m || !m->ents || m->cap == 0u)
        return KMRP_ERR_STATE;
    if (m->len * 10u >= m->cap * 7u) {
        /* Load factor ~0.7 — rebuild larger. */
        kmrp_id_map bigger;
        uint32_t j;
        kmrp_status st;
        memset(&bigger, 0, sizeof(bigger));
        st = id_map_init(&bigger, m->cap);
        if (st != KMRP_OK)
            return st;
        for (j = 0; j < m->cap; j++) {
            if (m->ents[j].occupied) {
                st = id_map_put(&bigger, m->ents[j].id, m->ents[j].handle,
                                collisions);
                if (st != KMRP_OK) {
                    id_map_clear(&bigger);
                    return st;
                }
            }
        }
        id_map_clear(m);
        *m = bigger;
    }

    start = mix_id(id) & m->mask;
    i = start;
    for (;;) {
        if (!m->ents[i].occupied) {
            m->ents[i].id = id;
            m->ents[i].handle = h;
            m->ents[i].occupied = 1u;
            m->len += 1u;
            if (collisions && steps)
                *collisions += steps;
            return KMRP_OK;
        }
        if (m->ents[i].id == id) {
            /* Last write wins; keep the newest handle. */
            m->ents[i].handle = h;
            return KMRP_OK;
        }
        steps += 1u;
        i = (i + 1u) & m->mask;
        if (i == start)
            return KMRP_ERR_FULL;
    }
}

static kmrp_status id_map_get(kmrp_id_map *m, uint32_t id, kmrp_handle *out,
                              uint32_t *lookups, uint32_t *hits,
                              uint32_t *misses)
{
    uint32_t i;
    uint32_t start;

    if (lookups)
        *lookups += 1u;
    if (!m || !m->ents || m->cap == 0u) {
        if (misses)
            *misses += 1u;
        return KMRP_ERR_NOTFOUND;
    }

    start = mix_id(id) & m->mask;
    i = start;
    for (;;) {
        if (!m->ents[i].occupied) {
            if (misses)
                *misses += 1u;
            return KMRP_ERR_NOTFOUND;
        }
        if (m->ents[i].id == id) {
            if (out)
                *out = m->ents[i].handle;
            if (hits)
                *hits += 1u;
            return KMRP_OK;
        }
        i = (i + 1u) & m->mask;
        if (i == start) {
            if (misses)
                *misses += 1u;
            return KMRP_ERR_NOTFOUND;
        }
    }
}

kmrp_derived_index *kmrp_derived_index_create(void)
{
    kmrp_derived_index *idx =
        (kmrp_derived_index *)calloc(1, sizeof(*idx));
    return idx;
}

void kmrp_derived_index_destroy(kmrp_derived_index *idx)
{
    if (!idx)
        return;
    id_map_clear(&idx->work);
    id_map_clear(&idx->fault);
    id_map_clear(&idx->part);
    memset(idx, 0, sizeof(*idx));
    free(idx);
}

void kmrp_derived_index_reset(kmrp_derived_index *idx)
{
    if (!idx)
        return;
    id_map_clear(&idx->work);
    id_map_clear(&idx->fault);
    id_map_clear(&idx->part);
    idx->build_epoch = 0u;
    idx->build_slab_gen = 0u;
    idx->lookups = 0u;
    idx->hits = 0u;
    idx->misses = 0u;
    idx->collisions = 0u;
    idx->ready = 0;
}

static kmrp_status insert_handles(kmrp_id_map *m, const kmrp_handle *arr,
                                  uint32_t len, const kmrp_slab *slab,
                                  uint32_t *collisions)
{
    uint32_t i;
    kmrp_status st;

    st = id_map_init(m, len);
    if (st != KMRP_OK)
        return st;

    for (i = 0; i < len; i++) {
        uint32_t id;
        if (!kmrp_slab_handle_live(slab, arr[i]))
            continue;
        id = kmrp_slab_id(slab, arr[i]);
        st = id_map_put(m, id, arr[i], collisions);
        if (st != KMRP_OK)
            return st;
    }
    return KMRP_OK;
}

kmrp_status kmrp_derived_index_build(kmrp_derived_index *idx, kmrp_session *s)
{
    kmrp_status st;

    if (!idx || !s)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    kmrp_derived_index_reset(idx);

    st = insert_handles(&idx->work, s->worklogs, s->worklog_len, &s->slab,
                        &idx->collisions);
    if (st != KMRP_OK)
        goto fail;

    st = insert_handles(&idx->fault, s->faults, s->fault_len, &s->slab,
                        &idx->collisions);
    if (st != KMRP_OK)
        goto fail;

    st = insert_handles(&idx->part, s->parts, s->part_len, &s->slab,
                        &idx->collisions);
    if (st != KMRP_OK)
        goto fail;

    idx->build_epoch = s->epoch;
    idx->build_slab_gen = kmrp_slab_generation(&s->slab);
    idx->ready = 1;
    s->index_ready = 1;
    return KMRP_OK;

fail:
    kmrp_derived_index_reset(idx);
    return st;
}

kmrp_status kmrp_derived_index_lookup_work(kmrp_derived_index *idx, uint32_t id,
                                           kmrp_handle *out)
{
    if (!idx || !idx->ready)
        return KMRP_ERR_STATE;
    return id_map_get(&idx->work, id, out, &idx->lookups, &idx->hits,
                      &idx->misses);
}

kmrp_status kmrp_derived_index_lookup_fault(kmrp_derived_index *idx, uint32_t id,
                                            kmrp_handle *out)
{
    if (!idx || !idx->ready)
        return KMRP_ERR_STATE;
    return id_map_get(&idx->fault, id, out, &idx->lookups, &idx->hits,
                      &idx->misses);
}

kmrp_status kmrp_derived_index_lookup_part(kmrp_derived_index *idx, uint32_t id,
                                           kmrp_handle *out)
{
    if (!idx || !idx->ready)
        return KMRP_ERR_STATE;
    return id_map_get(&idx->part, id, out, &idx->lookups, &idx->hits,
                      &idx->misses);
}

static kmrp_status view_from_map(kmrp_derived_index *idx, kmrp_id_map *m,
                                 kmrp_session *s, uint32_t id,
                                 kmrp_rec_view *out)
{
    kmrp_handle h;
    kmrp_status st;

    if (!idx || !s || !out)
        return KMRP_ERR_STATE;
    if (!idx->ready)
        return KMRP_ERR_STATE;

    st = id_map_get(m, id, &h, &idx->lookups, &idx->hits, &idx->misses);
    if (st != KMRP_OK)
        return st;

    /* Resolve through slab so the view tracks current generation. */
    return kmrp_slab_bind_view(&s->slab, h, out);
}

kmrp_status kmrp_derived_index_view_work(kmrp_derived_index *idx,
                                         kmrp_session *s, uint32_t id,
                                         kmrp_rec_view *out)
{
    return view_from_map(idx, &idx->work, s, id, out);
}

kmrp_status kmrp_derived_index_view_fault(kmrp_derived_index *idx,
                                          kmrp_session *s, uint32_t id,
                                          kmrp_rec_view *out)
{
    return view_from_map(idx, &idx->fault, s, id, out);
}

kmrp_status kmrp_derived_index_view_part(kmrp_derived_index *idx,
                                         kmrp_session *s, uint32_t id,
                                         kmrp_rec_view *out)
{
    return view_from_map(idx, &idx->part, s, id, out);
}

int kmrp_derived_index_ready(const kmrp_derived_index *idx)
{
    return idx && idx->ready;
}

uint32_t kmrp_derived_index_work_count(const kmrp_derived_index *idx)
{
    return idx ? idx->work.len : 0u;
}

uint32_t kmrp_derived_index_fault_count(const kmrp_derived_index *idx)
{
    return idx ? idx->fault.len : 0u;
}

uint32_t kmrp_derived_index_part_count(const kmrp_derived_index *idx)
{
    return idx ? idx->part.len : 0u;
}

void kmrp_derived_index_stats(const kmrp_derived_index *idx,
                              kmrp_derived_stats *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (!idx)
        return;
    out->work_entries = idx->work.len;
    out->fault_entries = idx->fault.len;
    out->part_entries = idx->part.len;
    out->lookups = idx->lookups;
    out->hits = idx->hits;
    out->misses = idx->misses;
    out->collisions = idx->collisions;
    out->build_epoch = idx->build_epoch;
    out->build_slab_gen = idx->build_slab_gen;
}
