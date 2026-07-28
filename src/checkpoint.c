#include "checkpoint.h"

#include "package_reader.h"
#include "slab.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

kmrp_checkpoint *kmrp_checkpoint_create(void)
{
    return (kmrp_checkpoint *)calloc(1, sizeof(kmrp_checkpoint));
}

void kmrp_checkpoint_clear(kmrp_checkpoint *cp)
{
    if (!cp)
        return;
    free(cp->worklogs);
    free(cp->faults);
    free(cp->parts);
    free(cp->xrefs);
    free(cp->sensors);
    free(cp->exts);
    memset(cp, 0, sizeof(*cp));
}

void kmrp_checkpoint_destroy(kmrp_checkpoint *cp)
{
    if (!cp)
        return;
    kmrp_checkpoint_clear(cp);
    free(cp);
}

static kmrp_status dup_handles(kmrp_handle **dst, uint32_t *dst_len,
                               const kmrp_handle *src, uint32_t src_len)
{
    kmrp_handle *n;

    *dst = NULL;
    *dst_len = 0u;
    if (!src || src_len == 0u)
        return KMRP_OK;

    n = (kmrp_handle *)malloc((size_t)src_len * sizeof(*n));
    if (!n)
        return KMRP_ERR_NOMEM;
    memcpy(n, src, (size_t)src_len * sizeof(*n));
    *dst = n;
    *dst_len = src_len;
    return KMRP_OK;
}

static uint64_t read_package_id(const kmrp_session *s)
{
    kmrp_endian e;
    kmrp_file_header hdr;

    if (!s || !s->package.data || s->package.len < KMRP_HEADER_SIZE)
        return 0ull;
    if (kmrp_parse_header_bytes(s->package.data, s->package.len, &e, &hdr,
                                NULL) != KMRP_OK)
        return 0ull;
    return hdr.package_id;
}

static uint32_t read_created_utc(const kmrp_session *s)
{
    kmrp_endian e;
    kmrp_file_header hdr;

    if (!s || !s->package.data || s->package.len < KMRP_HEADER_SIZE)
        return 0u;
    if (kmrp_parse_header_bytes(s->package.data, s->package.len, &e, &hdr,
                                NULL) != KMRP_OK)
        return 0u;
    return hdr.created_utc;
}

kmrp_status kmrp_checkpoint_save(kmrp_session *s)
{
    kmrp_checkpoint *cp;
    kmrp_status st;

    if (!s)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    if (!s->checkpoint) {
        s->checkpoint = kmrp_checkpoint_create();
        if (!s->checkpoint) {
            kmrp_diag_set(&s->diag, KMRP_ERR_NOMEM, 0u, 0u, 0u,
                          "checkpoint alloc failed");
            return KMRP_ERR_NOMEM;
        }
    }

    cp = s->checkpoint;
    kmrp_checkpoint_clear(cp);

    cp->epoch = s->epoch;
    cp->slab_generation = kmrp_slab_generation(&s->slab);
    cp->package_id = read_package_id(s);
    cp->created_utc = read_created_utc(s);
    cp->package_len = (uint32_t)((s->package.len > 0xffffffffu)
                                     ? 0xffffffffu
                                     : s->package.len);
    cp->legacy = s->legacy;
    cp->index_ready = s->index_ready;
    cp->xrefs_ready = s->xrefs_ready;
    cp->validated = s->validated;
    cp->aircraft = s->aircraft;
    cp->meta = s->meta;

    (void)snprintf(cp->epoch_note, sizeof(cp->epoch_note),
                   "epoch=%u gen=%u wlog=%u fault=%u part=%u", s->epoch,
                   cp->slab_generation, s->worklog_len, s->fault_len,
                   s->part_len);

    st = dup_handles(&cp->worklogs, &cp->worklog_len, s->worklogs,
                     s->worklog_len);
    if (st != KMRP_OK)
        goto fail;
    st = dup_handles(&cp->faults, &cp->fault_len, s->faults, s->fault_len);
    if (st != KMRP_OK)
        goto fail;
    st = dup_handles(&cp->parts, &cp->part_len, s->parts, s->part_len);
    if (st != KMRP_OK)
        goto fail;
    st = dup_handles(&cp->xrefs, &cp->xref_len, s->xrefs, s->xref_len);
    if (st != KMRP_OK)
        goto fail;
    st = dup_handles(&cp->sensors, &cp->sensor_len, s->sensors, s->sensor_len);
    if (st != KMRP_OK)
        goto fail;
    st = dup_handles(&cp->exts, &cp->ext_len, s->exts, s->ext_len);
    if (st != KMRP_OK)
        goto fail;

    cp->valid = 1;
    return KMRP_OK;

fail:
    kmrp_checkpoint_clear(cp);
    kmrp_diag_set(&s->diag, st, 0u, 0u, 0u, "checkpoint save failed");
    return st;
}

static kmrp_status replace_handles(kmrp_handle **arr, uint32_t *len,
                                   uint32_t *cap, const kmrp_handle *src,
                                   uint32_t src_len)
{
    kmrp_handle *n = NULL;

    free(*arr);
    *arr = NULL;
    *len = 0u;
    *cap = 0u;

    if (!src || src_len == 0u)
        return KMRP_OK;

    n = (kmrp_handle *)malloc((size_t)src_len * sizeof(*n));
    if (!n)
        return KMRP_ERR_NOMEM;
    memcpy(n, src, (size_t)src_len * sizeof(*n));
    *arr = n;
    *len = src_len;
    *cap = src_len;
    return KMRP_OK;
}

kmrp_status kmrp_checkpoint_restore(kmrp_session *s)
{
    kmrp_checkpoint *cp;
    kmrp_status st;

    if (!s)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;
    if (!s->checkpoint || !s->checkpoint->valid) {
        kmrp_diag_set(&s->diag, KMRP_ERR_STATE, 0u, 0u, 0u,
                      "no valid checkpoint to restore");
        return KMRP_ERR_STATE;
    }

    cp = s->checkpoint;

    /*
     * Restore derived snapshot metadata only: handle list copies and
     * readiness flags. The slab itself is not deep-copied; callers that
     * mutated slab contents after save keep those bytes, but the handle
     * tables revert to the observed generation snapshot.
     */
    s->aircraft = cp->aircraft;
    s->meta = cp->meta;
    s->legacy = cp->legacy;
    s->index_ready = cp->index_ready;
    s->xrefs_ready = cp->xrefs_ready;
    s->validated = cp->validated;

    st = replace_handles(&s->worklogs, &s->worklog_len, &s->worklog_cap,
                         cp->worklogs, cp->worklog_len);
    if (st != KMRP_OK)
        goto fail;
    st = replace_handles(&s->faults, &s->fault_len, &s->fault_cap, cp->faults,
                         cp->fault_len);
    if (st != KMRP_OK)
        goto fail;
    st = replace_handles(&s->parts, &s->part_len, &s->part_cap, cp->parts,
                         cp->part_len);
    if (st != KMRP_OK)
        goto fail;
    st = replace_handles(&s->xrefs, &s->xref_len, &s->xref_cap, cp->xrefs,
                         cp->xref_len);
    if (st != KMRP_OK)
        goto fail;
    st = replace_handles(&s->sensors, &s->sensor_len, &s->sensor_cap,
                         cp->sensors, cp->sensor_len);
    if (st != KMRP_OK)
        goto fail;
    st = replace_handles(&s->exts, &s->ext_len, &s->ext_cap, cp->exts,
                         cp->ext_len);
    if (st != KMRP_OK)
        goto fail;

    (void)cp->slab_generation;
    (void)cp->epoch;
    return KMRP_OK;

fail:
    kmrp_diag_set(&s->diag, st, 0u, 0u, 0u, "checkpoint restore failed");
    return st;
}

int kmrp_checkpoint_valid(const kmrp_checkpoint *cp)
{
    return cp && cp->valid;
}

uint32_t kmrp_checkpoint_observed_generation(const kmrp_checkpoint *cp)
{
    return cp ? cp->slab_generation : 0u;
}

uint64_t kmrp_checkpoint_package_id(const kmrp_checkpoint *cp)
{
    return cp ? cp->package_id : 0ull;
}
