#include "legacy.h"

#include "endian_codec.h"
#include "observer.h"
#include "section_dir.h"
#include "slab.h"
#include "util.h"

#include <string.h>

kmrp_status kmrp_legacy_decode_worklog_v1(kmrp_endian e, const uint8_t *src,
                                          size_t len, kmrp_worklog *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_WORKLOG_V1)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->id);
    kmrp_decode_u32(e, src + 4, &out->station_str);
    kmrp_decode_u32(e, src + 8, &out->tech_str);
    kmrp_decode_u32(e, src + 12, &out->description_str);
    kmrp_decode_u32(e, src + 16, &out->ata_ref);
    kmrp_decode_u32(e, src + 20, &out->opened_utc);
    kmrp_decode_u32(e, src + 24, &out->closed_utc);
    kmrp_decode_u16(e, src + 28, &out->status);
    kmrp_decode_u16(e, src + 30, &out->severity);
    kmrp_decode_u32(e, src + 32, &out->hours_spent_x100);
    kmrp_decode_u32(e, src + 36, &out->flags);
    /* v1 has no EXTN payload fields. */
    out->ext_payload_off = 0u;
    out->ext_payload_len = 0u;
    return KMRP_OK;
}

int kmrp_legacy_session_needs_migrate(const kmrp_session *s)
{
    if (!s)
        return 0;
    return s->legacy != 0;
}

static kmrp_status rewrite_worklog_at(kmrp_session *s, uint32_t index,
                                      const kmrp_worklog *wl)
{
    void *p;
    kmrp_handle h;

    if (!s || !wl || index >= s->worklog_len)
        return KMRP_ERR_RANGE;

    h = s->worklogs[index];
    if (!kmrp_slab_handle_live(&s->slab, h))
        return KMRP_ERR_NOTFOUND;
    if (kmrp_slab_size(&s->slab, h) < sizeof(*wl))
        return KMRP_ERR_RANGE;

    p = kmrp_slab_ptr_mut(&s->slab, h);
    if (!p)
        return KMRP_ERR_INTERNAL;
    memcpy(p, wl, sizeof(*wl));
    return KMRP_OK;
}

static kmrp_status migrate_worklogs_from_package(kmrp_session *s)
{
    const kmrp_sect_ent *ent;
    kmrp_endian e;
    const uint8_t *blob;
    uint32_t i;
    uint32_t n;
    size_t wire;

    if (!s->dir || !s->package.data)
        return KMRP_ERR_STATE;

    ent = kmrp_section_dir_find(s->dir, KMRP_TAG_WLOG);
    if (!ent)
        return KMRP_OK; /* nothing to migrate */

    if (!kmrp_section_dir_range_ok(ent, s->package.len))
        return KMRP_ERR_RANGE;

    e = s->dir->endian;
    blob = s->package.data + ent->offset;
    wire = KMRP_WIRE_WORKLOG_V1;

    /*
     * Prefer v1 packing when the section length divides cleanly by 40 and
     * does not divide by the current 48-byte wire size.
     */
    if (ent->length > 0u && (ent->length % KMRP_WIRE_WORKLOG) == 0u &&
        (ent->length % KMRP_WIRE_WORKLOG_V1) != 0u) {
        wire = KMRP_WIRE_WORKLOG;
    } else if (ent->length > 0u &&
               (ent->length % KMRP_WIRE_WORKLOG_V1) == 0u) {
        wire = KMRP_WIRE_WORKLOG_V1;
    } else if (ent->record_count > 0u &&
               (size_t)ent->record_count * KMRP_WIRE_WORKLOG_V1 <=
                   ent->length) {
        wire = KMRP_WIRE_WORKLOG_V1;
    }

    if (wire != KMRP_WIRE_WORKLOG_V1)
        return KMRP_OK; /* already current packing */

    n = ent->record_count;
    if (n == 0u)
        n = (uint32_t)(ent->length / wire);
    if (n > s->worklog_len)
        n = s->worklog_len;
    if ((size_t)n * wire > ent->length)
        return KMRP_ERR_RANGE;

    for (i = 0; i < n; i++) {
        kmrp_worklog wl;
        kmrp_status st;
        const uint8_t *row = blob + (size_t)i * wire;

        st = kmrp_legacy_decode_worklog_v1(e, row, wire, &wl);
        if (st != KMRP_OK)
            return st;
        if (wl.id == 0u)
            wl.id = i + 1u;

        st = rewrite_worklog_at(s, i, &wl);
        if (st != KMRP_OK)
            return st;
    }

    return KMRP_OK;
}

static void zero_ext_links(kmrp_session *s)
{
    uint32_t i;

    if (!s)
        return;

    for (i = 0; i < s->worklog_len; i++) {
        kmrp_worklog *wl;
        kmrp_handle h = s->worklogs[i];
        if (!kmrp_slab_handle_live(&s->slab, h))
            continue;
        if (kmrp_slab_size(&s->slab, h) < sizeof(*wl))
            continue;
        wl = (kmrp_worklog *)kmrp_slab_ptr_mut(&s->slab, h);
        if (!wl)
            continue;
        wl->ext_payload_off = 0u;
        wl->ext_payload_len = 0u;
    }
}

kmrp_status kmrp_legacy_migrate(kmrp_session *s)
{
    kmrp_status st;
    int had_extn = 0;

    if (!s)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    if (!s->legacy) {
        /* Already current; still normalize EXTN absences. */
        if (s->dir)
            had_extn = kmrp_section_dir_has(s->dir, KMRP_TAG_EXTN);
        if (!had_extn && s->ext_len == 0u)
            zero_ext_links(s);
        return KMRP_OK;
    }

    if (!s->opts.allow_legacy) {
        kmrp_diag_set(&s->diag, KMRP_ERR_LEGACY, 0u, 0u, 0u,
                      "legacy migrate refused (allow_legacy=0)");
        return KMRP_ERR_LEGACY;
    }

    st = migrate_worklogs_from_package(s);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, KMRP_TAG_WLOG, 0u, 0u,
                      "legacy worklog migrate failed");
        return st;
    }

    if (s->dir)
        had_extn = kmrp_section_dir_has(s->dir, KMRP_TAG_EXTN);
    if (!had_extn || s->ext_len == 0u)
        zero_ext_links(s);

    /* Promote meta schema_rev when present. */
    if (kmrp_slab_handle_live(&s->slab, s->meta)) {
        kmrp_meta *m = (kmrp_meta *)kmrp_slab_ptr_mut(&s->slab, s->meta);
        if (m && kmrp_slab_size(&s->slab, s->meta) >= sizeof(*m)) {
            if (m->schema_rev < KMRP_VERSION_CURRENT)
                m->schema_rev = KMRP_VERSION_CURRENT;
        }
    }

    s->legacy = 0;
    s->validated = 0;
    kmrp_observer_emit(s, KMRP_EV_RESET, KMRP_VERSION_CURRENT, s->worklog_len);
    return KMRP_OK;
}

kmrp_status kmrp_migrate_legacy(kmrp_session *s)
{
    return kmrp_legacy_migrate(s);
}
