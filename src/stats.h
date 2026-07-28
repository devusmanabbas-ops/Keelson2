/* Session statistics reset and snapshot helpers. */
#ifndef KEELSON_INTERNAL_STATS_H
#define KEELSON_INTERNAL_STATS_H

#include "keelson/keelson.h"
#include "session.h"

#ifdef __cplusplus
extern "C" {
#endif

void kmrp_stats_reset(kmrp_stats *st);
void kmrp_stats_snapshot(const kmrp_session *s, kmrp_stats *out);

/* Merge counter fields from src into dst (additive). */
void kmrp_stats_accumulate(kmrp_stats *dst, const kmrp_stats *src);

/* Sync slab_bytes / cache counters from live subsystems into s->stats. */
void kmrp_stats_refresh_live(kmrp_session *s);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_STATS_H */
