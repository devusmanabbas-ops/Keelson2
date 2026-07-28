#include "xref_resolve.h"

#include "derived_index.h"
#include "slab.h"

#include <stdlib.h>
#include <string.h>

/* Session may stash a graph pointer via observer/extension later; for now
 * resolve_all validates in place and updates session stats/flags. */

void kmrp_xref_graph_init(kmrp_xref_graph *g)
{
    if (!g)
        return;
    memset(g, 0, sizeof(*g));
}

static void adj_clear(kmrp_xref_adj *a)
{
    if (!a)
        return;
    if (a->owned) {
        free(a->offsets);
        free(a->edges);
    }
    memset(a, 0, sizeof(*a));
}

void kmrp_xref_graph_reset(kmrp_xref_graph *g)
{
    if (!g)
        return;
    free(g->edges);
    adj_clear(&g->work_to_fault);
    adj_clear(&g->work_to_part);
    adj_clear(&g->fault_to_part);
    adj_clear(&g->sensor_to_work);
    memset(g, 0, sizeof(*g));
}

void kmrp_xref_graph_destroy(kmrp_xref_graph *g)
{
    kmrp_xref_graph_reset(g);
}

static int id_in_handles(const kmrp_slab *slab, const kmrp_handle *arr,
                         uint32_t len, uint32_t id)
{
    uint32_t i;
    for (i = 0; i < len; i++) {
        if (!kmrp_slab_handle_live(slab, arr[i]))
            continue;
        if (kmrp_slab_id(slab, arr[i]) == id)
            return 1;
    }
    return 0;
}

static int work_exists(kmrp_session *s, uint32_t id)
{
    if (s->derived && kmrp_derived_index_ready(s->derived)) {
        kmrp_handle h;
        if (kmrp_derived_index_lookup_work(s->derived, id, &h) == KMRP_OK)
            return 1;
        return 0;
    }
    return id_in_handles(&s->slab, s->worklogs, s->worklog_len, id);
}

static int fault_exists(kmrp_session *s, uint32_t id)
{
    if (s->derived && kmrp_derived_index_ready(s->derived)) {
        kmrp_handle h;
        if (kmrp_derived_index_lookup_fault(s->derived, id, &h) == KMRP_OK)
            return 1;
        return 0;
    }
    return id_in_handles(&s->slab, s->faults, s->fault_len, id);
}

static int part_exists(kmrp_session *s, uint32_t id)
{
    if (s->derived && kmrp_derived_index_ready(s->derived)) {
        kmrp_handle h;
        if (kmrp_derived_index_lookup_part(s->derived, id, &h) == KMRP_OK)
            return 1;
        return 0;
    }
    return id_in_handles(&s->slab, s->parts, s->part_len, id);
}

static int sensor_exists(kmrp_session *s, uint32_t id)
{
    return id_in_handles(&s->slab, s->sensors, s->sensor_len, id);
}

kmrp_status kmrp_xref_validate_one(kmrp_session *s, const kmrp_xref *x,
                                   int *ok_out)
{
    int ok = 0;

    if (!s || !x)
        return KMRP_ERR_STATE;

    switch ((kmrp_xref_kind)x->kind) {
    case KMRP_XREF_WORK_FAULT:
        ok = work_exists(s, x->left_id) && fault_exists(s, x->right_id);
        break;
    case KMRP_XREF_WORK_PART:
        ok = work_exists(s, x->left_id) && part_exists(s, x->right_id);
        break;
    case KMRP_XREF_FAULT_PART:
        ok = fault_exists(s, x->left_id) && part_exists(s, x->right_id);
        break;
    case KMRP_XREF_SENSOR_WORK:
        ok = sensor_exists(s, x->left_id) && work_exists(s, x->right_id);
        break;
    case KMRP_XREF_EXT_LINK:
        /* Soft link — accept if either side is non-zero. */
        ok = (x->left_id != 0u) || (x->right_id != 0u);
        break;
    default:
        ok = 0;
        break;
    }

    if (ok_out)
        *ok_out = ok;
    return ok ? KMRP_OK : KMRP_ERR_XREF;
}

static uint32_t max_id_in(const kmrp_slab *slab, const kmrp_handle *arr,
                          uint32_t len)
{
    uint32_t i;
    uint32_t m = 0u;
    for (i = 0; i < len; i++) {
        uint32_t id;
        if (!kmrp_slab_handle_live(slab, arr[i]))
            continue;
        id = kmrp_slab_id(slab, arr[i]);
        if (id > m)
            m = id;
    }
    return m;
}

static kmrp_status adj_build_csr(kmrp_xref_adj *adj, uint32_t node_cap,
                                 const kmrp_xref_edge *edges, uint32_t edge_len,
                                 int (*match)(const kmrp_xref_edge *e),
                                 uint32_t (*left_of)(const kmrp_xref_edge *e),
                                 uint32_t (*right_of)(const kmrp_xref_edge *e))
{
    uint32_t i;
    uint32_t *counts = NULL;
    uint32_t total = 0u;

    adj_clear(adj);
    if (node_cap == 0u)
        node_cap = 1u;

    adj->offsets = (uint32_t *)calloc((size_t)node_cap + 1u, sizeof(uint32_t));
    if (!adj->offsets)
        return KMRP_ERR_NOMEM;
    adj->owned = 1;
    adj->node_cap = node_cap;

    counts = (uint32_t *)calloc(node_cap, sizeof(uint32_t));
    if (!counts) {
        adj_clear(adj);
        return KMRP_ERR_NOMEM;
    }

    for (i = 0; i < edge_len; i++) {
        uint32_t L;
        if (!match(&edges[i]))
            continue;
        L = left_of(&edges[i]);
        if (L >= node_cap)
            continue;
        counts[L] += 1u;
        total += 1u;
    }

    adj->offsets[0] = 0u;
    for (i = 0; i < node_cap; i++)
        adj->offsets[i + 1u] = adj->offsets[i] + counts[i];

    adj->edges = (uint32_t *)calloc(total ? total : 1u, sizeof(uint32_t));
    if (!adj->edges) {
        free(counts);
        adj_clear(adj);
        return KMRP_ERR_NOMEM;
    }
    adj->edge_len = total;
    memset(counts, 0, (size_t)node_cap * sizeof(uint32_t));

    for (i = 0; i < edge_len; i++) {
        uint32_t L;
        uint32_t pos;
        if (!match(&edges[i]))
            continue;
        L = left_of(&edges[i]);
        if (L >= node_cap)
            continue;
        pos = adj->offsets[L] + counts[L];
        adj->edges[pos] = i; /* store edge table index */
        counts[L] += 1u;
        (void)right_of; /* adjacency is left→edge; right recovered from edge */
    }

    free(counts);
    return KMRP_OK;
}

static int is_work_fault(const kmrp_xref_edge *e)
{
    return e->kind == KMRP_XREF_WORK_FAULT;
}
static int is_work_part(const kmrp_xref_edge *e)
{
    return e->kind == KMRP_XREF_WORK_PART;
}
static int is_fault_part(const kmrp_xref_edge *e)
{
    return e->kind == KMRP_XREF_FAULT_PART;
}
static int is_sensor_work(const kmrp_xref_edge *e)
{
    return e->kind == KMRP_XREF_SENSOR_WORK;
}
static uint32_t edge_left(const kmrp_xref_edge *e)
{
    return e->left_id;
}
static uint32_t edge_right(const kmrp_xref_edge *e)
{
    return e->right_id;
}

kmrp_status kmrp_xref_build_graph(kmrp_session *s, kmrp_xref_graph *g)
{
    uint32_t i;
    uint32_t unresolved = 0u;
    uint32_t validated = 0u;
    uint32_t work_cap;
    uint32_t fault_cap;
    uint32_t sensor_cap;
    kmrp_status st;

    if (!s || !g)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    kmrp_xref_graph_reset(g);

    if (s->xref_len > 0u) {
        g->edges = (kmrp_xref_edge *)calloc(s->xref_len, sizeof(*g->edges));
        if (!g->edges)
            return KMRP_ERR_NOMEM;
        g->edge_cap = s->xref_len;
    }

    for (i = 0; i < s->xref_len; i++) {
        const kmrp_xref *x;
        kmrp_xref_edge *e;
        int ok = 0;

        x = (const kmrp_xref *)kmrp_slab_ptr(&s->slab, s->xrefs[i]);
        if (!x)
            continue;

        st = kmrp_xref_validate_one(s, x, &ok);
        if (!ok || st != KMRP_OK) {
            unresolved += 1u;
            kmrp_diag_set(&s->diag, KMRP_ERR_XREF, KMRP_TAG_XRIF, x->id, i,
                          "xref %u kind=%u left=%u right=%u unresolved",
                          x->id, (unsigned)x->kind, x->left_id, x->right_id);
            /* Still record the edge so adjacency can expose soft links. */
        } else {
            validated += 1u;
        }

        if (g->edge_len >= g->edge_cap)
            continue;
        e = &g->edges[g->edge_len++];
        e->xref_id = x->id;
        e->kind = x->kind;
        e->flags = x->flags;
        e->left_id = x->left_id;
        e->right_id = x->right_id;
        e->xref_handle = s->xrefs[i];
    }

    work_cap = max_id_in(&s->slab, s->worklogs, s->worklog_len) + 1u;
    fault_cap = max_id_in(&s->slab, s->faults, s->fault_len) + 1u;
    sensor_cap = max_id_in(&s->slab, s->sensors, s->sensor_len) + 1u;
    if (work_cap < 1u)
        work_cap = 1u;
    if (fault_cap < 1u)
        fault_cap = 1u;
    if (sensor_cap < 1u)
        sensor_cap = 1u;

    /* Cap CSR size to avoid pathological id spaces. */
    if (work_cap > KMRP_MAX_WORKLOG + 1u)
        work_cap = KMRP_MAX_WORKLOG + 1u;
    if (fault_cap > KMRP_MAX_FAULTS + 1u)
        fault_cap = KMRP_MAX_FAULTS + 1u;
    if (sensor_cap > KMRP_MAX_SENSORS + 1u)
        sensor_cap = KMRP_MAX_SENSORS + 1u;

    st = adj_build_csr(&g->work_to_fault, work_cap, g->edges, g->edge_len,
                       is_work_fault, edge_left, edge_right);
    if (st != KMRP_OK)
        goto fail;
    st = adj_build_csr(&g->work_to_part, work_cap, g->edges, g->edge_len,
                       is_work_part, edge_left, edge_right);
    if (st != KMRP_OK)
        goto fail;
    st = adj_build_csr(&g->fault_to_part, fault_cap, g->edges, g->edge_len,
                       is_fault_part, edge_left, edge_right);
    if (st != KMRP_OK)
        goto fail;
    st = adj_build_csr(&g->sensor_to_work, sensor_cap, g->edges, g->edge_len,
                       is_sensor_work, edge_left, edge_right);
    if (st != KMRP_OK)
        goto fail;

    g->unresolved = unresolved;
    g->validated = validated;
    g->ready = 1;
    return unresolved ? KMRP_ERR_XREF : KMRP_OK;

fail:
    kmrp_xref_graph_reset(g);
    return st;
}

/* Also validate intrinsic links on fault.correlated_work and sensor.work_link. */
static uint32_t validate_intrinsic_links(kmrp_session *s)
{
    uint32_t i;
    uint32_t bad = 0u;

    for (i = 0; i < s->fault_len; i++) {
        const kmrp_fault *f =
            (const kmrp_fault *)kmrp_slab_ptr(&s->slab, s->faults[i]);
        if (!f)
            continue;
        if (f->correlated_work != 0u && !work_exists(s, f->correlated_work)) {
            bad += 1u;
            kmrp_diag_set(&s->diag, KMRP_ERR_XREF, KMRP_TAG_FCOD, f->id, i,
                          "fault %u correlated_work %u missing", f->id,
                          f->correlated_work);
        }
    }

    for (i = 0; i < s->sensor_len; i++) {
        const kmrp_sensor_hdr *h =
            (const kmrp_sensor_hdr *)kmrp_slab_ptr(&s->slab, s->sensors[i]);
        if (!h)
            continue;
        if (h->work_link != 0u && !work_exists(s, h->work_link)) {
            bad += 1u;
            kmrp_diag_set(&s->diag, KMRP_ERR_XREF, KMRP_TAG_SENS, h->id, i,
                          "sensor %u work_link %u missing", h->id, h->work_link);
        }
    }

    return bad;
}

kmrp_status kmrp_xref_resolve_all(kmrp_session *s)
{
    kmrp_xref_graph graph;
    kmrp_status st;
    uint32_t intrinsic;

    if (!s)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    kmrp_xref_graph_init(&graph);
    st = kmrp_xref_build_graph(s, &graph);

    intrinsic = validate_intrinsic_links(s);
    s->stats.xref_resolved = (uint64_t)graph.validated;

    if (intrinsic) {
        kmrp_xref_graph_destroy(&graph);
        s->xrefs_ready = 0;
        return KMRP_ERR_XREF;
    }

    if (st == KMRP_OK) {
        s->xrefs_ready = 1;
    } else if (s->opts.flags & KMRP_OPT_F_RECOVER_SOFT) {
        /* Soft mode: accept partial graphs. */
        s->xrefs_ready = 1;
        s->stats.validation_warnings += (uint64_t)graph.unresolved;
        st = KMRP_OK;
    } else {
        s->xrefs_ready = 0;
    }

    /*
     * Graph is built for validation side-effects and adjacency probing during
     * this call. Session currently does not retain the graph pointer; destroy
     * after resolve. Future session fields may adopt ownership.
     */
    kmrp_xref_graph_destroy(&graph);
    return st;
}

uint32_t kmrp_xref_adj_degree(const kmrp_xref_adj *adj, uint32_t id)
{
    if (!adj || !adj->offsets || id >= adj->node_cap)
        return 0u;
    return adj->offsets[id + 1u] - adj->offsets[id];
}

kmrp_status kmrp_xref_adj_neighbors(const kmrp_xref_adj *adj, uint32_t id,
                                    const uint32_t **edge_ids, uint32_t *count)
{
    uint32_t deg;
    if (!adj || !edge_ids || !count)
        return KMRP_ERR_STATE;
    if (!adj->offsets || id >= adj->node_cap) {
        *edge_ids = NULL;
        *count = 0u;
        return KMRP_ERR_RANGE;
    }
    deg = adj->offsets[id + 1u] - adj->offsets[id];
    *count = deg;
    *edge_ids = deg ? &adj->edges[adj->offsets[id]] : NULL;
    return KMRP_OK;
}
