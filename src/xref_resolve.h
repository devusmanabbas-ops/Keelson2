/* Cross-reference validation and adjacency construction. */
#ifndef KEELSON_INTERNAL_XREF_RESOLVE_H
#define KEELSON_INTERNAL_XREF_RESOLVE_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"
#include "session.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kmrp_xref_edge {
    uint32_t    xref_id;
    uint16_t    kind;
    uint16_t    flags;
    uint32_t    left_id;
    uint32_t    right_id;
    kmrp_handle xref_handle; /* handle into slab-owned xref record */
} kmrp_xref_edge;

typedef struct kmrp_xref_adj {
    uint32_t *offsets; /* length = node_cap + 1 (CSR) */
    uint32_t *edges;   /* edge indices into edge table */
    uint32_t  node_cap;
    uint32_t  edge_len;
    int       owned; /* 1 if malloc'd; 0 if borrowed from slab block */
} kmrp_xref_adj;

typedef struct kmrp_xref_graph {
    kmrp_xref_edge *edges;
    uint32_t        edge_len;
    uint32_t        edge_cap;
    kmrp_xref_adj   work_to_fault;
    kmrp_xref_adj   work_to_part;
    kmrp_xref_adj   fault_to_part;
    kmrp_xref_adj   sensor_to_work;
    uint32_t        unresolved;
    uint32_t        validated;
    int             ready;
} kmrp_xref_graph;

void kmrp_xref_graph_init(kmrp_xref_graph *g);
void kmrp_xref_graph_reset(kmrp_xref_graph *g);
void kmrp_xref_graph_destroy(kmrp_xref_graph *g);

/* Validate one xref against live session id tables. */
kmrp_status kmrp_xref_validate_one(kmrp_session *s, const kmrp_xref *x,
                                   int *ok_out);

/* Resolve all session xrefs: validate + build adjacency (malloc CSR). */
kmrp_status kmrp_xref_resolve_all(kmrp_session *s);

/* Optional: attach / query a graph stored on the side (session may embed). */
kmrp_status kmrp_xref_build_graph(kmrp_session *s, kmrp_xref_graph *g);

uint32_t kmrp_xref_adj_degree(const kmrp_xref_adj *adj, uint32_t id);
kmrp_status kmrp_xref_adj_neighbors(const kmrp_xref_adj *adj, uint32_t id,
                                    const uint32_t **edge_ids, uint32_t *count);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_XREF_RESOLVE_H */
