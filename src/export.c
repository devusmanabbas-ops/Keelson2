#include "export.h"

#include "endian_codec.h"
#include "observer.h"
#include "package_reader.h"
#include "rec_cache.h"
#include "slab.h"
#include "strtab.h"
#include "util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- growable export buffer ------------------------------------------- */

kmrp_export_buf *kmrp_export_buf_create(void)
{
    kmrp_export_buf *b = (kmrp_export_buf *)calloc(1, sizeof(*b));
    return b;
}

void kmrp_export_buf_destroy(kmrp_export_buf *b)
{
    if (!b)
        return;
    free(b->data);
    free(b);
}

void kmrp_export_buf_clear(kmrp_export_buf *b)
{
    if (!b)
        return;
    b->len = 0u;
}

const uint8_t *kmrp_export_buf_data(const kmrp_export_buf *b)
{
    return b ? b->data : NULL;
}

size_t kmrp_export_buf_size(const kmrp_export_buf *b)
{
    return b ? b->len : 0u;
}

kmrp_status kmrp_export_buf_reserve(kmrp_export_buf *b, size_t need)
{
    uint8_t *nd;
    size_t ncap;

    if (!b)
        return KMRP_ERR_STATE;
    if (need <= b->cap)
        return KMRP_OK;

    ncap = b->cap ? b->cap : 256u;
    while (ncap < need) {
        if (ncap > (SIZE_MAX / 2u))
            return KMRP_ERR_FULL;
        ncap *= 2u;
    }
    nd = (uint8_t *)realloc(b->data, ncap);
    if (!nd)
        return KMRP_ERR_NOMEM;
    b->data = nd;
    b->cap = ncap;
    return KMRP_OK;
}

kmrp_status kmrp_export_buf_append(kmrp_export_buf *b, const void *src,
                                   size_t n)
{
    kmrp_status st;

    if (!b)
        return KMRP_ERR_STATE;
    if (n == 0u)
        return KMRP_OK;
    if (!src)
        return KMRP_ERR_STATE;

    if (b->len > SIZE_MAX - n)
        return KMRP_ERR_FULL;
    st = kmrp_export_buf_reserve(b, b->len + n);
    if (st != KMRP_OK)
        return st;
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return KMRP_OK;
}

kmrp_status kmrp_export_buf_append_byte(kmrp_export_buf *b, uint8_t c)
{
    return kmrp_export_buf_append(b, &c, 1u);
}

kmrp_status kmrp_export_buf_printf(kmrp_export_buf *b, const char *fmt, ...)
{
    va_list ap;
    va_list aq;
    int n;
    kmrp_status st;

    if (!b || !fmt)
        return KMRP_ERR_STATE;

    va_start(ap, fmt);
    va_copy(aq, ap);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_end(aq);
        return KMRP_ERR_INTERNAL;
    }

    st = kmrp_export_buf_reserve(b, b->len + (size_t)n + 1u);
    if (st != KMRP_OK) {
        va_end(aq);
        return st;
    }
    (void)vsnprintf((char *)b->data + b->len, (size_t)n + 1u, fmt, aq);
    va_end(aq);
    b->len += (size_t)n;
    return KMRP_OK;
}

/* ---- string / view helpers -------------------------------------------- */

const char *kmrp_export_str(const kmrp_session *s, uint32_t idx, size_t *len)
{
    const char *p = NULL;
    size_t n = 0u;

    if (len)
        *len = 0u;
    if (!s || !s->strtab)
        return "";
    if (kmrp_strtab_get(s->strtab, idx, &p, &n) != KMRP_OK || !p)
        return "";
    if (len)
        *len = n;
    return p;
}

static kmrp_status csv_escape_append(kmrp_export_buf *b, const char *s,
                                     size_t n)
{
    size_t i;
    int need_quotes = 0;
    kmrp_status st;

    if (!s)
        s = "";
    if (n == (size_t)-1)
        n = strlen(s);

    for (i = 0; i < n; i++) {
        if (s[i] == '"' || s[i] == ',' || s[i] == '\n' || s[i] == '\r') {
            need_quotes = 1;
            break;
        }
    }

    if (!need_quotes)
        return kmrp_export_buf_append(b, s, n);

    st = kmrp_export_buf_append_byte(b, (uint8_t)'"');
    if (st != KMRP_OK)
        return st;
    for (i = 0; i < n; i++) {
        if (s[i] == '"') {
            st = kmrp_export_buf_append(b, "\"\"", 2u);
            if (st != KMRP_OK)
                return st;
        } else {
            st = kmrp_export_buf_append_byte(b, (uint8_t)s[i]);
            if (st != KMRP_OK)
                return st;
        }
    }
    return kmrp_export_buf_append_byte(b, (uint8_t)'"');
}

/*
 * Prefer hot rec_cache when present and warmed for this session epoch.
 * On hot hit, the returned view.data pointer is used as-is — export does
 * not call kmrp_slab_refresh_view (hot epoch stability assumption).
 */
kmrp_status kmrp_export_resolve_worklog(kmrp_session *s, uint32_t index,
                                        kmrp_rec_view *out, int *from_hot)
{
    kmrp_handle h;
    uint32_t id;
    kmrp_status st;
    uint32_t gen;

    if (from_hot)
        *from_hot = 0;
    if (!s || !out)
        return KMRP_ERR_STATE;
    if (index >= s->worklog_len)
        return KMRP_ERR_NOTFOUND;

    h = s->worklogs[index];
    if (!kmrp_slab_handle_live(&s->slab, h))
        return KMRP_ERR_NOTFOUND;

    id = kmrp_slab_id(&s->slab, h);
    gen = kmrp_slab_generation(&s->slab);

    if (s->rec_cache) {
        st = kmrp_rec_cache_lookup_hot(s->rec_cache, (uint32_t)KMRP_REC_WORKLOG,
                                       id, s->epoch, gen, out);
        if (st == KMRP_OK && out->data && out->size >= sizeof(kmrp_worklog)) {
            if (from_hot)
                *from_hot = 1;
            s->stats.cache_hits += 1u;
            return KMRP_OK;
        }
        s->stats.cache_misses += 1u;
    }

    st = kmrp_slab_bind_view(&s->slab, h, out);
    if (st != KMRP_OK)
        return st;
    if (!out->data || out->size < sizeof(kmrp_worklog))
        return KMRP_ERR_RANGE;
    return KMRP_OK;
}

static kmrp_status resolve_rec(kmrp_session *s, kmrp_rec_kind kind,
                               kmrp_handle h, kmrp_rec_view *out, int *from_hot)
{
    uint32_t id;
    uint32_t gen;
    kmrp_status st;

    if (from_hot)
        *from_hot = 0;
    if (!s || !out)
        return KMRP_ERR_STATE;
    if (!kmrp_slab_handle_live(&s->slab, h))
        return KMRP_ERR_NOTFOUND;

    id = kmrp_slab_id(&s->slab, h);
    gen = kmrp_slab_generation(&s->slab);

    if (s->rec_cache) {
        st = kmrp_rec_cache_lookup_hot(s->rec_cache, (uint32_t)kind, id,
                                       s->epoch, gen, out);
        if (st == KMRP_OK && out->data) {
            if (from_hot)
                *from_hot = 1;
            return KMRP_OK;
        }
    }

    return kmrp_slab_bind_view(&s->slab, h, out);
}

/* ---- summary ---------------------------------------------------------- */

static kmrp_status append_aircraft_summary(kmrp_session *s, kmrp_export_buf *b)
{
    kmrp_rec_view view;
    const kmrp_aircraft *ac;
    int hot = 0;
    kmrp_status st;
    size_t slen;
    const char *tail;
    const char *type;
    const char *serial;
    const char *op;

    if (!kmrp_slab_handle_live(&s->slab, s->aircraft)) {
        return kmrp_export_buf_printf(b, "aircraft: (none)\n");
    }

    st = resolve_rec(s, KMRP_REC_AIRCRAFT, s->aircraft, &view, &hot);
    if (st != KMRP_OK)
        return kmrp_export_buf_printf(b, "aircraft: (unreadable)\n");

    /* Hot path: read fields directly from view.data — no refresh. */
    (void)hot;
    ac = (const kmrp_aircraft *)view.data;
    if (!ac || view.size < sizeof(*ac))
        return kmrp_export_buf_printf(b, "aircraft: (truncated)\n");

    tail = kmrp_export_str(s, ac->tail_str, &slen);
    type = kmrp_export_str(s, ac->type_str, &slen);
    serial = kmrp_export_str(s, ac->serial_str, &slen);
    op = kmrp_export_str(s, ac->operator_str, &slen);

    return kmrp_export_buf_printf(
        b,
        "aircraft:\n"
        "  tail=%s type=%s serial=%s operator=%s\n"
        "  ata=%u fleet=%u hours=%u cycles=%u last_mx=%u flags=0x%x\n",
        tail, type, serial, op, (unsigned)ac->ata_chapter,
        (unsigned)ac->fleet_code, (unsigned)ac->hours_airframe,
        (unsigned)ac->cycles, (unsigned)ac->last_mx_utc,
        (unsigned)ac->flags);
}

static kmrp_status append_meta_summary(kmrp_session *s, kmrp_export_buf *b)
{
    kmrp_rec_view view;
    const kmrp_meta *m;
    int hot = 0;
    kmrp_status st;
    size_t slen;

    if (!kmrp_slab_handle_live(&s->slab, s->meta))
        return kmrp_export_buf_printf(b, "meta: (none)\n");

    st = resolve_rec(s, KMRP_REC_META, s->meta, &view, &hot);
    if (st != KMRP_OK)
        return kmrp_export_buf_printf(b, "meta: (unreadable)\n");
    (void)hot;

    m = (const kmrp_meta *)view.data;
    if (!m || view.size < sizeof(*m))
        return kmrp_export_buf_printf(b, "meta: (truncated)\n");

    return kmrp_export_buf_printf(
        b,
        "meta:\n"
        "  facility=%s tool=%s inspector=%s\n"
        "  notes=%s schema_rev=%u flags=0x%x source=0x%llx\n",
        kmrp_export_str(s, m->facility_str, &slen),
        kmrp_export_str(s, m->tool_str, &slen),
        kmrp_export_str(s, m->inspector_str, &slen),
        kmrp_export_str(s, m->notes_str, &slen),
        (unsigned)m->schema_rev, (unsigned)m->flags,
        (unsigned long long)m->source_package);
}

kmrp_status kmrp_export_summary(kmrp_session *s, kmrp_export_buf *buf)
{
    kmrp_status st;
    uint64_t pkg_id = 0ull;
    uint32_t created = 0u;

    if (!s || !buf)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    kmrp_export_buf_clear(buf);

    if (s->package.data && s->package.len >= KMRP_HEADER_SIZE) {
        kmrp_endian e;
        kmrp_file_header hdr;
        if (kmrp_parse_header_bytes(s->package.data, s->package.len, &e, &hdr,
                                    NULL) == KMRP_OK) {
            pkg_id = hdr.package_id;
            created = hdr.created_utc;
        }
    }

    st = kmrp_export_buf_printf(
        buf,
        "keelson export summary\n"
        "epoch=%u slab_gen=%u legacy=%d open=%d\n"
        "package_id=0x%llx created_utc=%u package_bytes=%zu\n"
        "counts: worklog=%u fault=%u part=%u xref=%u sensor=%u ext=%u str=%u\n",
        s->epoch, kmrp_slab_generation(&s->slab), s->legacy, s->open,
        (unsigned long long)pkg_id, (unsigned)created, s->package.len,
        s->worklog_len, s->fault_len, s->part_len, s->xref_len, s->sensor_len,
        s->ext_len, s->strtab ? kmrp_strtab_count(s->strtab) : 0u);
    if (st != KMRP_OK)
        return st;

    st = append_aircraft_summary(s, buf);
    if (st != KMRP_OK)
        return st;
    st = append_meta_summary(s, buf);
    if (st != KMRP_OK)
        return st;

    st = kmrp_export_buf_printf(
        buf,
        "stats: decoded=%llu cache_hits=%llu cache_misses=%llu "
        "slab_grows=%llu exports=%llu\n",
        (unsigned long long)s->stats.records_decoded,
        (unsigned long long)s->stats.cache_hits,
        (unsigned long long)s->stats.cache_misses,
        (unsigned long long)s->stats.slab_grows,
        (unsigned long long)s->stats.exports);
    if (st != KMRP_OK)
        return st;

    s->stats.exports += 1u;
    kmrp_observer_export(s, 1u, (uint32_t)buf->len);
    return KMRP_OK;
}

/* ---- worklog CSV table ------------------------------------------------ */

kmrp_status kmrp_export_worklog_table(kmrp_session *s, kmrp_export_buf *buf)
{
    uint32_t i;
    kmrp_status st;
    uint32_t hot_hits = 0u;

    if (!s || !buf)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    kmrp_export_buf_clear(buf);

    st = kmrp_export_buf_printf(
        buf,
        "id,station,tech,description,ata_ref,opened_utc,closed_utc,"
        "status,severity,hours_spent_x100,flags,ext_off,ext_len\n");
    if (st != KMRP_OK)
        return st;

    for (i = 0; i < s->worklog_len; i++) {
        kmrp_rec_view view;
        const kmrp_worklog *wl;
        int from_hot = 0;
        size_t slen;
        const char *station;
        const char *tech;
        const char *desc;

        st = kmrp_export_resolve_worklog(s, i, &view, &from_hot);
        if (st != KMRP_OK)
            continue;
        if (from_hot)
            hot_hits += 1u;

        /*
         * Read fields directly from view.data. On hot cache hits this
         * intentionally skips kmrp_slab_refresh_view.
         */
        wl = (const kmrp_worklog *)view.data;
        if (!wl)
            continue;

        station = kmrp_export_str(s, wl->station_str, &slen);
        tech = kmrp_export_str(s, wl->tech_str, &slen);
        desc = kmrp_export_str(s, wl->description_str, &slen);

        st = kmrp_export_buf_printf(buf, "%u,", (unsigned)wl->id);
        if (st != KMRP_OK)
            return st;
        st = csv_escape_append(buf, station, (size_t)-1);
        if (st != KMRP_OK)
            return st;
        st = kmrp_export_buf_append_byte(buf, (uint8_t)',');
        if (st != KMRP_OK)
            return st;
        st = csv_escape_append(buf, tech, (size_t)-1);
        if (st != KMRP_OK)
            return st;
        st = kmrp_export_buf_append_byte(buf, (uint8_t)',');
        if (st != KMRP_OK)
            return st;
        st = csv_escape_append(buf, desc, (size_t)-1);
        if (st != KMRP_OK)
            return st;
        st = kmrp_export_buf_printf(
            buf, ",%u,%u,%u,%u,%u,%u,0x%x,%u,%u\n", (unsigned)wl->ata_ref,
            (unsigned)wl->opened_utc, (unsigned)wl->closed_utc,
            (unsigned)wl->status, (unsigned)wl->severity,
            (unsigned)wl->hours_spent_x100, (unsigned)wl->flags,
            (unsigned)wl->ext_payload_off, (unsigned)wl->ext_payload_len);
        if (st != KMRP_OK)
            return st;
    }

    (void)hot_hits;
    s->stats.exports += 1u;
    kmrp_observer_export(s, 2u, (uint32_t)buf->len);
    return KMRP_OK;
}

/* ---- binary package re-serialize -------------------------------------- */

typedef struct export_sect {
    uint32_t tag;
    uint32_t record_count;
    uint32_t payload_off; /* relative to start of payload region */
    uint32_t payload_len;
    uint32_t crc32;
} export_sect;

static kmrp_status append_strtab_blob(kmrp_session *s, kmrp_export_buf *payload)
{
    uint32_t i;
    uint32_t count;
    uint8_t hdr[4];
    kmrp_status st;

    count = s->strtab ? kmrp_strtab_count(s->strtab) : 0u;
    kmrp_write_u32_le(hdr, count);
    st = kmrp_export_buf_append(payload, hdr, 4u);
    if (st != KMRP_OK)
        return st;

    for (i = 0; i < count; i++) {
        const char *p = NULL;
        size_t n = 0u;
        uint8_t lenb[2];
        uint16_t ln;

        if (kmrp_strtab_get(s->strtab, i, &p, &n) != KMRP_OK || !p)
            n = 0u;
        if (n > 0xffffu)
            n = 0xffffu;
        ln = (uint16_t)n;
        kmrp_write_u16_le(lenb, ln);
        st = kmrp_export_buf_append(payload, lenb, 2u);
        if (st != KMRP_OK)
            return st;
        if (n > 0u) {
            st = kmrp_export_buf_append(payload, p, n);
            if (st != KMRP_OK)
                return st;
        }
    }
    return KMRP_OK;
}

static kmrp_status append_fixed_section(kmrp_session *s, kmrp_export_buf *payload,
                                        kmrp_rec_kind kind,
                                        const kmrp_handle *handles,
                                        uint32_t count, size_t rec_size,
                                        kmrp_status (*encode)(kmrp_endian,
                                                              const void *,
                                                              uint8_t *,
                                                              size_t),
                                        uint32_t *wrote)
{
    uint32_t i;
    uint8_t row[64];
    kmrp_status st;

    *wrote = 0u;
    if (rec_size > sizeof(row))
        return KMRP_ERR_INTERNAL;

    for (i = 0; i < count; i++) {
        kmrp_rec_view view;
        int hot = 0;

        st = resolve_rec(s, kind, handles[i], &view, &hot);
        if (st != KMRP_OK)
            continue;
        (void)hot;
        if (!view.data || view.size < rec_size)
            continue;

        /*
         * Hot cache path: encode from view.data without refreshing the
         * slab view generation.
         */
        st = encode(KMRP_ENDIAN_LE, view.data, row, sizeof(row));
        if (st != KMRP_OK)
            return st;
        st = kmrp_export_buf_append(payload, row, rec_size);
        if (st != KMRP_OK)
            return st;
        *wrote += 1u;
    }
    return KMRP_OK;
}

/* Thin adapters so append_fixed_section can take a uniform encode fn. */
static kmrp_status enc_wl(kmrp_endian e, const void *p, uint8_t *d, size_t n)
{
    return kmrp_encode_worklog(e, (const kmrp_worklog *)p, d, n);
}
static kmrp_status enc_fault(kmrp_endian e, const void *p, uint8_t *d, size_t n)
{
    return kmrp_encode_fault(e, (const kmrp_fault *)p, d, n);
}
static kmrp_status enc_part(kmrp_endian e, const void *p, uint8_t *d, size_t n)
{
    return kmrp_encode_part(e, (const kmrp_part *)p, d, n);
}
static kmrp_status enc_xref(kmrp_endian e, const void *p, uint8_t *d, size_t n)
{
    return kmrp_encode_xref(e, (const kmrp_xref *)p, d, n);
}
static kmrp_status enc_ext(kmrp_endian e, const void *p, uint8_t *d, size_t n)
{
    return kmrp_encode_ext_rec(e, (const kmrp_ext_rec *)p, d, n);
}

static kmrp_status push_sect(export_sect *sects, uint32_t *nsect, uint32_t tag,
                             uint32_t count, uint32_t off, uint32_t len,
                             const uint8_t *payload_base)
{
    export_sect *e;
    if (*nsect >= KMRP_MAX_SECTIONS)
        return KMRP_ERR_FULL;
    e = &sects[*nsect];
    e->tag = tag;
    e->record_count = count;
    e->payload_off = off;
    e->payload_len = len;
    e->crc32 = (len > 0u && payload_base) ? kmrp_crc32(payload_base + off, len)
                                          : 0u;
    *nsect += 1u;
    return KMRP_OK;
}

kmrp_status kmrp_export_package(kmrp_session *s, kmrp_export_buf *buf)
{
    kmrp_export_buf payload;
    export_sect sects[KMRP_MAX_SECTIONS];
    uint32_t nsect = 0u;
    kmrp_status st;
    uint32_t i;
    size_t table_off;
    size_t payload_base_off;
    size_t total;
    kmrp_file_header hdr;
    kmrp_footer foot;
    uint8_t hdr_bytes[KMRP_HEADER_SIZE];
    uint8_t foot_bytes[KMRP_FOOTER_SIZE];
    uint8_t ent_bytes[KMRP_SECT_ENT_SIZE];
    uint64_t pkg_id = 0ull;
    uint32_t created = 0u;
    uint32_t wrote;

    if (!s || !buf)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    kmrp_export_buf_clear(buf);
    memset(&payload, 0, sizeof(payload));
    memset(sects, 0, sizeof(sects));

    /* Compact path: echo original package bytes when requested and present. */
    if ((s->opts.flags & KMRP_OPT_F_EXPORT_COMPACT) && s->package.data &&
        s->package.len > 0u) {
        st = kmrp_export_buf_append(buf, s->package.data, s->package.len);
        if (st != KMRP_OK)
            return st;
        s->stats.exports += 1u;
        kmrp_observer_export(s, 3u, (uint32_t)buf->len);
        return KMRP_OK;
    }

    if (s->package.data && s->package.len >= KMRP_HEADER_SIZE) {
        kmrp_endian e;
        kmrp_file_header oh;
        if (kmrp_parse_header_bytes(s->package.data, s->package.len, &e, &oh,
                                    NULL) == KMRP_OK) {
            pkg_id = oh.package_id;
            created = oh.created_utc;
        }
    }
    if (pkg_id == 0ull)
        pkg_id = ((uint64_t)s->epoch << 32) | (uint64_t)s->worklog_len;

    /* Build contiguous payload region (section bodies only). */
    {
        size_t off0 = payload.len;
        st = append_strtab_blob(s, &payload);
        if (st != KMRP_OK)
            goto fail;
        st = push_sect(sects, &nsect, KMRP_TAG_STRT,
                       s->strtab ? kmrp_strtab_count(s->strtab) : 0u,
                       (uint32_t)off0, (uint32_t)(payload.len - off0),
                       payload.data);
        if (st != KMRP_OK)
            goto fail;
    }

    if (kmrp_slab_handle_live(&s->slab, s->aircraft)) {
        kmrp_rec_view view;
        int hot = 0;
        uint8_t row[KMRP_WIRE_AIRCRAFT];
        size_t off0 = payload.len;
        st = resolve_rec(s, KMRP_REC_AIRCRAFT, s->aircraft, &view, &hot);
        if (st == KMRP_OK && view.data && view.size >= sizeof(kmrp_aircraft)) {
            (void)hot;
            st = kmrp_encode_aircraft(KMRP_ENDIAN_LE,
                                      (const kmrp_aircraft *)view.data, row,
                                      sizeof(row));
            if (st != KMRP_OK)
                goto fail;
            st = kmrp_export_buf_append(&payload, row, KMRP_WIRE_AIRCRAFT);
            if (st != KMRP_OK)
                goto fail;
            st = push_sect(sects, &nsect, KMRP_TAG_ACFT, 1u, (uint32_t)off0,
                           KMRP_WIRE_AIRCRAFT, payload.data);
            if (st != KMRP_OK)
                goto fail;
        }
    }

    if (kmrp_slab_handle_live(&s->slab, s->meta)) {
        kmrp_rec_view view;
        int hot = 0;
        uint8_t row[KMRP_WIRE_META];
        size_t off0 = payload.len;
        st = resolve_rec(s, KMRP_REC_META, s->meta, &view, &hot);
        if (st == KMRP_OK && view.data && view.size >= sizeof(kmrp_meta)) {
            (void)hot;
            st = kmrp_encode_meta(KMRP_ENDIAN_LE, (const kmrp_meta *)view.data,
                                  row, sizeof(row));
            if (st != KMRP_OK)
                goto fail;
            st = kmrp_export_buf_append(&payload, row, KMRP_WIRE_META);
            if (st != KMRP_OK)
                goto fail;
            st = push_sect(sects, &nsect, KMRP_TAG_META, 1u, (uint32_t)off0,
                           KMRP_WIRE_META, payload.data);
            if (st != KMRP_OK)
                goto fail;
        }
    }

    {
        size_t off0 = payload.len;
        st = append_fixed_section(s, &payload, KMRP_REC_WORKLOG, s->worklogs,
                                  s->worklog_len, KMRP_WIRE_WORKLOG, enc_wl,
                                  &wrote);
        if (st != KMRP_OK)
            goto fail;
        if (wrote > 0u) {
            st = push_sect(sects, &nsect, KMRP_TAG_WLOG, wrote, (uint32_t)off0,
                           (uint32_t)(payload.len - off0), payload.data);
            if (st != KMRP_OK)
                goto fail;
        }
    }

    {
        size_t off0 = payload.len;
        st = append_fixed_section(s, &payload, KMRP_REC_FAULT, s->faults,
                                  s->fault_len, KMRP_WIRE_FAULT, enc_fault,
                                  &wrote);
        if (st != KMRP_OK)
            goto fail;
        if (wrote > 0u) {
            st = push_sect(sects, &nsect, KMRP_TAG_FCOD, wrote, (uint32_t)off0,
                           (uint32_t)(payload.len - off0), payload.data);
            if (st != KMRP_OK)
                goto fail;
        }
    }

    {
        size_t off0 = payload.len;
        st = append_fixed_section(s, &payload, KMRP_REC_PART, s->parts,
                                  s->part_len, KMRP_WIRE_PART, enc_part,
                                  &wrote);
        if (st != KMRP_OK)
            goto fail;
        if (wrote > 0u) {
            st = push_sect(sects, &nsect, KMRP_TAG_PART, wrote, (uint32_t)off0,
                           (uint32_t)(payload.len - off0), payload.data);
            if (st != KMRP_OK)
                goto fail;
        }
    }

    {
        size_t off0 = payload.len;
        st = append_fixed_section(s, &payload, KMRP_REC_XREF, s->xrefs,
                                  s->xref_len, KMRP_WIRE_XREF, enc_xref,
                                  &wrote);
        if (st != KMRP_OK)
            goto fail;
        if (wrote > 0u) {
            st = push_sect(sects, &nsect, KMRP_TAG_XRIF, wrote, (uint32_t)off0,
                           (uint32_t)(payload.len - off0), payload.data);
            if (st != KMRP_OK)
                goto fail;
        }
    }

    if (s->ext_len > 0u) {
        size_t off0 = payload.len;
        st = append_fixed_section(s, &payload, KMRP_REC_EXT, s->exts, s->ext_len,
                                  KMRP_WIRE_EXT, enc_ext, &wrote);
        if (st != KMRP_OK)
            goto fail;
        if (wrote > 0u) {
            st = push_sect(sects, &nsect, KMRP_TAG_EXTN, wrote, (uint32_t)off0,
                           (uint32_t)(payload.len - off0), payload.data);
            if (st != KMRP_OK)
                goto fail;
        }
    }

    /* FOOT placeholder entry — actual footer bytes appended after table. */
    st = push_sect(sects, &nsect, KMRP_TAG_FOOT, 1u, 0u, KMRP_FOOTER_SIZE,
                   NULL);
    if (st != KMRP_OK)
        goto fail;

    table_off = KMRP_HEADER_SIZE;
    payload_base_off = table_off + (size_t)nsect * KMRP_SECT_ENT_SIZE;
    total = payload_base_off + payload.len + KMRP_FOOTER_SIZE;

    /* Fix FOOT entry absolute offset. */
    sects[nsect - 1u].payload_off =
        (uint32_t)(payload_base_off + payload.len);
    sects[nsect - 1u].payload_len = KMRP_FOOTER_SIZE;

    /* Relocate section payload offsets to absolute package offsets. */
    for (i = 0; i + 1u < nsect; i++) {
        sects[i].payload_off =
            (uint32_t)(payload_base_off + sects[i].payload_off);
    }

    memset(&hdr, 0, sizeof(hdr));
    hdr.magic[0] = KMRP_MAGIC_0;
    hdr.magic[1] = KMRP_MAGIC_1;
    hdr.magic[2] = KMRP_MAGIC_2;
    hdr.magic[3] = KMRP_MAGIC_3;
    hdr.version = KMRP_VERSION_CURRENT;
    hdr.endian_marker = 0xFFFEu;
    hdr.flags = 0u;
    hdr.section_count = nsect;
    hdr.section_off = (uint32_t)table_off;
    hdr.package_id = pkg_id;
    hdr.created_utc = created ? created : 0u;

    st = kmrp_encode_file_header(KMRP_ENDIAN_LE, &hdr, hdr_bytes,
                                 sizeof(hdr_bytes));
    if (st != KMRP_OK)
        goto fail;
    /* Compute header CRC with field zeroed. */
    {
        uint8_t tmp[KMRP_HEADER_SIZE];
        memcpy(tmp, hdr_bytes, sizeof(tmp));
        tmp[12] = tmp[13] = tmp[14] = tmp[15] = 0;
        hdr.header_crc = kmrp_crc32(tmp, sizeof(tmp));
        kmrp_write_u32_le(hdr_bytes + 12, hdr.header_crc);
    }

    st = kmrp_export_buf_reserve(buf, total);
    if (st != KMRP_OK)
        goto fail;
    st = kmrp_export_buf_append(buf, hdr_bytes, KMRP_HEADER_SIZE);
    if (st != KMRP_OK)
        goto fail;

    for (i = 0; i < nsect; i++) {
        kmrp_sect_ent ent;
        memset(&ent, 0, sizeof(ent));
        ent.tag = sects[i].tag;
        ent.flags = 0u;
        ent.offset = sects[i].payload_off;
        ent.length = sects[i].payload_len;
        ent.record_count = sects[i].record_count;
        ent.crc32 = sects[i].crc32;
        st = kmrp_encode_sect_ent(KMRP_ENDIAN_LE, &ent, ent_bytes,
                                  sizeof(ent_bytes));
        if (st != KMRP_OK)
            goto fail;
        st = kmrp_export_buf_append(buf, ent_bytes, KMRP_SECT_ENT_SIZE);
        if (st != KMRP_OK)
            goto fail;
    }

    if (payload.len > 0u) {
        st = kmrp_export_buf_append(buf, payload.data, payload.len);
        if (st != KMRP_OK)
            goto fail;
    }

    memset(&foot, 0, sizeof(foot));
    foot.tag = KMRP_TAG_FOOT;
    foot.flags = 0u;
    foot.body_crc = payload.len ? kmrp_crc32(payload.data, payload.len) : 0u;
    foot.section_crc =
        kmrp_crc32(buf->data + table_off, (size_t)nsect * KMRP_SECT_ENT_SIZE);
    foot.package_id = pkg_id;
    foot.total_bytes = (uint32_t)total;
    st = kmrp_encode_footer(KMRP_ENDIAN_LE, &foot, foot_bytes,
                            sizeof(foot_bytes));
    if (st != KMRP_OK)
        goto fail;
    st = kmrp_export_buf_append(buf, foot_bytes, KMRP_FOOTER_SIZE);
    if (st != KMRP_OK)
        goto fail;

    free(payload.data);
    s->stats.exports += 1u;
    kmrp_observer_export(s, 3u, (uint32_t)buf->len);
    return KMRP_OK;

fail:
    free(payload.data);
    kmrp_diag_set(&s->diag, st != KMRP_OK ? st : KMRP_ERR_EXPORT, 0u, 0u, 0u,
                  "export_package failed");
    return st != KMRP_OK ? st : KMRP_ERR_EXPORT;
}
