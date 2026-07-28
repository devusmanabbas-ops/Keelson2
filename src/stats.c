#include "stats.h"

#include "rec_cache.h"
#include "slab.h"

#include <string.h>

void kmrp_stats_reset(kmrp_stats *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
}

void kmrp_stats_snapshot(const kmrp_session *s, kmrp_stats *out)
{
    if (!out)
        return;
    if (!s) {
        memset(out, 0, sizeof(*out));
        return;
    }
    *out = s->stats;
}

void kmrp_stats_accumulate(kmrp_stats *dst, const kmrp_stats *src)
{
    if (!dst || !src)
        return;
    dst->bytes_read += src->bytes_read;
    dst->records_decoded += src->records_decoded;
    dst->cache_hits += src->cache_hits;
    dst->cache_misses += src->cache_misses;
    dst->cache_evictions += src->cache_evictions;
    dst->slab_grows += src->slab_grows;
    dst->slab_bytes = src->slab_bytes; /* gauge: take latest */
    dst->exports += src->exports;
    dst->reopens += src->reopens;
    dst->repairs += src->repairs;
    dst->xref_resolved += src->xref_resolved;
    dst->validation_warnings += src->validation_warnings;
}

void kmrp_stats_refresh_live(kmrp_session *s)
{
    if (!s)
        return;

    s->stats.slab_bytes = (uint64_t)kmrp_slab_used(&s->slab);
    s->stats.slab_grows = (uint64_t)kmrp_slab_grow_count(&s->slab);

    if (s->rec_cache) {
        s->stats.cache_hits = (uint64_t)kmrp_rec_cache_hits(s->rec_cache);
        s->stats.cache_misses = (uint64_t)kmrp_rec_cache_misses(s->rec_cache);
        s->stats.cache_evictions =
            (uint64_t)kmrp_rec_cache_evictions(s->rec_cache);
    }
}
