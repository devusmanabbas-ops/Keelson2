#include "cursor.h"

#include "slab.h"

#include <stdlib.h>
#include <string.h>

static kmrp_status select_table(kmrp_session *s, kmrp_rec_kind kind,
                                kmrp_handle **handles, uint32_t *count)
{
    switch (kind) {
    case KMRP_REC_WORKLOG:
        *handles = s->worklogs;
        *count = s->worklog_len;
        return KMRP_OK;
    case KMRP_REC_FAULT:
        *handles = s->faults;
        *count = s->fault_len;
        return KMRP_OK;
    case KMRP_REC_PART:
        *handles = s->parts;
        *count = s->part_len;
        return KMRP_OK;
    case KMRP_REC_XREF:
        *handles = s->xrefs;
        *count = s->xref_len;
        return KMRP_OK;
    case KMRP_REC_SENSOR:
        *handles = s->sensors;
        *count = s->sensor_len;
        return KMRP_OK;
    case KMRP_REC_EXT:
        *handles = s->exts;
        *count = s->ext_len;
        return KMRP_OK;
    default:
        return KMRP_ERR_RANGE;
    }
}

kmrp_cursor *kmrp_cursor_open(kmrp_session *s, kmrp_rec_kind kind)
{
    kmrp_cursor *c;
    kmrp_handle *handles = NULL;
    uint32_t count = 0u;
    kmrp_status st;

    if (!s || !s->open)
        return NULL;

    st = select_table(s, kind, &handles, &count);
    if (st != KMRP_OK)
        return NULL;

    c = (kmrp_cursor *)calloc(1, sizeof(*c));
    if (!c)
        return NULL;

    c->session = s;
    c->kind = kind;
    c->index = 0u;
    c->count = count;
    c->handles = handles; /* borrowed; session owns the array */
    c->has_last = 0;
    c->closed = 0;
    return c;
}

static kmrp_status bind_at(kmrp_cursor *c, uint32_t index, kmrp_rec_view *out)
{
    kmrp_handle h;
    kmrp_status st;

    if (!c || !c->session || !out)
        return KMRP_ERR_STATE;
    if (index >= c->count)
        return KMRP_ERR_NOTFOUND;

    h = c->handles[index];
    if (!kmrp_slab_handle_live(&c->session->slab, h))
        return KMRP_ERR_NOTFOUND;

    /*
     * Always bind through the slab so the returned view carries the current
     * generation. If we already have a last view for this handle, refresh
     * it in case growth relocated the base.
     */
    if (c->has_last && c->last.handle.slot == h.slot) {
        c->last.handle = h;
        st = kmrp_slab_refresh_view(&c->session->slab, &c->last);
        if (st != KMRP_OK) {
            st = kmrp_slab_bind_view(&c->session->slab, h, &c->last);
            if (st != KMRP_OK)
                return st;
        }
        *out = c->last;
        return KMRP_OK;
    }

    st = kmrp_slab_bind_view(&c->session->slab, h, out);
    if (st != KMRP_OK)
        return st;
    c->last = *out;
    c->has_last = 1;
    return KMRP_OK;
}

kmrp_status kmrp_cursor_next(kmrp_cursor *c, kmrp_rec_view *out)
{
    kmrp_status st;
    uint32_t start;

    if (!c || c->closed)
        return KMRP_ERR_CLOSED;
    if (!c->session || !c->session->open)
        return KMRP_ERR_CLOSED;
    if (!out)
        return KMRP_ERR_STATE;

    /* Refresh handle table pointers in case session rebuilt arrays. */
    {
        kmrp_handle *handles = NULL;
        uint32_t count = 0u;
        st = select_table(c->session, c->kind, &handles, &count);
        if (st != KMRP_OK)
            return st;
        c->handles = handles;
        c->count = count;
    }

    start = c->index;
    while (c->index < c->count) {
        uint32_t i = c->index++;
        st = bind_at(c, i, out);
        if (st == KMRP_OK)
            return KMRP_OK;
        /* Skip dead slots; continue scanning. */
        (void)start;
    }

    return KMRP_ERR_NOTFOUND;
}

void kmrp_cursor_close(kmrp_cursor *c)
{
    if (!c)
        return;
    c->closed = 1;
    c->handles = NULL;
    c->session = NULL;
    c->has_last = 0;
    memset(&c->last, 0, sizeof(c->last));
    free(c);
}

uint32_t kmrp_cursor_index(const kmrp_cursor *c)
{
    return c ? c->index : 0u;
}

kmrp_rec_kind kmrp_cursor_kind(const kmrp_cursor *c)
{
    return c ? c->kind : KMRP_REC_NONE;
}

kmrp_status kmrp_cursor_peek(kmrp_cursor *c, kmrp_rec_view *out)
{
    if (!c || c->closed)
        return KMRP_ERR_CLOSED;
    if (!out)
        return KMRP_ERR_STATE;
    if (c->index >= c->count)
        return KMRP_ERR_NOTFOUND;
    return bind_at(c, c->index, out);
}

kmrp_status kmrp_cursor_rewind(kmrp_cursor *c)
{
    if (!c || c->closed)
        return KMRP_ERR_CLOSED;
    c->index = 0u;
    c->has_last = 0;
    memset(&c->last, 0, sizeof(c->last));
    return KMRP_OK;
}
