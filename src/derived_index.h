/* Id→handle derived index for worklog / fault / part tables. */
#ifndef KEELSON_INTERNAL_DERIVED_INDEX_H
#define KEELSON_INTERNAL_DERIVED_INDEX_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"
#include "session.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Derived index stores HANDLES, not raw slab pointers. After slab growth the
 * handles remain valid; resolve through kmrp_slab_ptr / kmrp_slab_bind_view
 * when a typed view is required.
 */
typedef struct kmrp_id_map_ent {
    uint32_t    id;
    kmrp_handle handle;
    uint32_t    occupied; /* 0 free, 1 live */
} kmrp_id_map_ent;

typedef struct kmrp_id_map {
    kmrp_id_map_ent *ents;
    uint32_t         cap;  /* power of two */
    uint32_t         len;
    uint32_t         mask;
} kmrp_id_map;

typedef struct kmrp_derived_index {
    kmrp_id_map work;
    kmrp_id_map fault;
    kmrp_id_map part;
    uint32_t    build_epoch;
    uint32_t    build_slab_gen;
    uint32_t    lookups;
    uint32_t    hits;
    uint32_t    misses;
    uint32_t    collisions;
    int         ready;
} kmrp_derived_index;

kmrp_derived_index *kmrp_derived_index_create(void);
void                kmrp_derived_index_destroy(kmrp_derived_index *idx);
void                kmrp_derived_index_reset(kmrp_derived_index *idx);

kmrp_status kmrp_derived_index_build(kmrp_derived_index *idx, kmrp_session *s);

kmrp_status kmrp_derived_index_lookup_work(kmrp_derived_index *idx, uint32_t id,
                                           kmrp_handle *out);
kmrp_status kmrp_derived_index_lookup_fault(kmrp_derived_index *idx, uint32_t id,
                                            kmrp_handle *out);
kmrp_status kmrp_derived_index_lookup_part(kmrp_derived_index *idx, uint32_t id,
                                           kmrp_handle *out);

/* Bind a view for a looked-up handle against the live slab. */
kmrp_status kmrp_derived_index_view_work(kmrp_derived_index *idx,
                                         kmrp_session *s, uint32_t id,
                                         kmrp_rec_view *out);
kmrp_status kmrp_derived_index_view_fault(kmrp_derived_index *idx,
                                          kmrp_session *s, uint32_t id,
                                          kmrp_rec_view *out);
kmrp_status kmrp_derived_index_view_part(kmrp_derived_index *idx,
                                         kmrp_session *s, uint32_t id,
                                         kmrp_rec_view *out);

int      kmrp_derived_index_ready(const kmrp_derived_index *idx);
uint32_t kmrp_derived_index_work_count(const kmrp_derived_index *idx);
uint32_t kmrp_derived_index_fault_count(const kmrp_derived_index *idx);
uint32_t kmrp_derived_index_part_count(const kmrp_derived_index *idx);

typedef struct kmrp_derived_stats {
    uint32_t work_entries;
    uint32_t fault_entries;
    uint32_t part_entries;
    uint32_t lookups;
    uint32_t hits;
    uint32_t misses;
    uint32_t collisions;
    uint32_t build_epoch;
    uint32_t build_slab_gen;
} kmrp_derived_stats;

void kmrp_derived_index_stats(const kmrp_derived_index *idx,
                              kmrp_derived_stats *out);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_DERIVED_INDEX_H */
