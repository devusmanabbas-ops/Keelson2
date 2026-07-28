#include "recover.h"

#include "decoder.h"
#include "endian_codec.h"
#include "observer.h"
#include "package_reader.h"
#include "parse_sm.h"
#include "section_dir.h"
#include "strtab.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

void kmrp_recover_report_clear(kmrp_recover_report *r)
{
    if (!r)
        return;
    memset(r, 0, sizeof(*r));
}

static int tag_bytes_eq(const uint8_t *p, const char tag[4])
{
    return p[0] == (uint8_t)tag[0] && p[1] == (uint8_t)tag[1] &&
           p[2] == (uint8_t)tag[2] && p[3] == (uint8_t)tag[3];
}

static uint32_t ascii_tag_u32(const char tag[4])
{
    return ((uint32_t)(uint8_t)tag[0] << 24) |
           ((uint32_t)(uint8_t)tag[1] << 16) |
           ((uint32_t)(uint8_t)tag[2] << 8) |
           (uint32_t)(uint8_t)tag[3];
}

static int match_known_ascii_tag(const uint8_t *p, uint32_t *tag_out)
{
    static const char *const names[] = {
        "STRT", "ACFT", "WLOG", "FCOD", "PART", "XRIF",
        "SENS", "META", "IDX1", "EXTN", "FOOT"
    };
    size_t i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (tag_bytes_eq(p, names[i])) {
            *tag_out = ascii_tag_u32(names[i]);
            return 1;
        }
    }
    return 0;
}

uint32_t kmrp_recover_scan_tags(const uint8_t *data, size_t len,
                                uint32_t *offs_out, uint32_t *tags_out,
                                uint32_t max_out)
{
    size_t i;
    uint32_t n = 0u;

    if (!data || len < 4u || !offs_out || !tags_out || max_out == 0u)
        return 0u;

    for (i = 0; i + 4u <= len && n < max_out; i++) {
        uint32_t tag;
        if (!match_known_ascii_tag(data + i, &tag))
            continue;
        /* Skip dense repeats inside string payloads: require alignment-ish. */
        if ((i % 4u) != 0u && i > KMRP_HEADER_SIZE)
            continue;
        offs_out[n] = (uint32_t)i;
        tags_out[n] = tag;
        n += 1u;
        i += 3u; /* loop will +1 */
    }
    return n;
}

static void clear_session_tables(kmrp_session *s)
{
    free(s->worklogs);
    free(s->faults);
    free(s->parts);
    free(s->xrefs);
    free(s->sensors);
    free(s->exts);
    s->worklogs = NULL;
    s->faults = NULL;
    s->parts = NULL;
    s->xrefs = NULL;
    s->sensors = NULL;
    s->exts = NULL;
    s->worklog_len = s->worklog_cap = 0u;
    s->fault_len = s->fault_cap = 0u;
    s->part_len = s->part_cap = 0u;
    s->xref_len = s->xref_cap = 0u;
    s->sensor_len = s->sensor_cap = 0u;
    s->ext_len = s->ext_cap = 0u;
    s->aircraft = KMRP_HANDLE_NONE;
    s->meta = KMRP_HANDLE_NONE;
    s->index_ready = 0;
    s->xrefs_ready = 0;
    s->validated = 0;
}

static kmrp_status ensure_dir(kmrp_session *s)
{
    if (s->dir)
        return KMRP_OK;
    s->dir = (struct kmrp_section_dir *)calloc(1, sizeof(kmrp_section_dir));
    if (!s->dir)
        return KMRP_ERR_NOMEM;
    kmrp_section_dir_init(s->dir);
    return KMRP_OK;
}

static kmrp_status ensure_decoder(kmrp_session *s)
{
    size_t scratch;
    if (s->decoder)
        return KMRP_OK;
    scratch = s->opts.decoder_scratch ? s->opts.decoder_scratch : 4096u;
    s->decoder = kmrp_decoder_create(scratch);
    if (!s->decoder)
        return KMRP_ERR_NOMEM;
    return KMRP_OK;
}

static size_t guess_payload_len(uint32_t tag, const uint8_t *data, size_t len,
                                size_t off, size_t next_off)
{
    size_t avail;
    size_t wire = 0;
    (void)data;

    if (next_off > off && next_off <= len)
        avail = next_off - off;
    else if (off < len)
        avail = len - off;
    else
        return 0;

    /* Payload starts after the 4-byte tag for soft-scanned sections. */
    if (avail <= 4u)
        return 0;
    avail -= 4u;

    switch (tag) {
    case KMRP_TAG_WLOG: wire = KMRP_WIRE_WORKLOG; break;
    case KMRP_TAG_FCOD: wire = KMRP_WIRE_FAULT; break;
    case KMRP_TAG_PART: wire = KMRP_WIRE_PART; break;
    case KMRP_TAG_XRIF: wire = KMRP_WIRE_XREF; break;
    case KMRP_TAG_ACFT: return avail < KMRP_WIRE_AIRCRAFT ? avail
                                                          : KMRP_WIRE_AIRCRAFT;
    case KMRP_TAG_META: return avail < KMRP_WIRE_META ? avail : KMRP_WIRE_META;
    case KMRP_TAG_EXTN: wire = KMRP_WIRE_EXT; break;
    case KMRP_TAG_IDX1: wire = KMRP_WIRE_INDEX; break;
    case KMRP_TAG_FOOT: return avail < KMRP_FOOTER_SIZE ? avail
                                                        : KMRP_FOOTER_SIZE;
    case KMRP_TAG_STRT:
    case KMRP_TAG_SENS:
        return avail;
    default:
        return avail;
    }

    if (wire == 0)
        return avail;
    return (avail / wire) * wire;
}

static kmrp_status rebuild_dir_from_scan(kmrp_session *s, const uint8_t *data,
                                         size_t len, uint32_t *offs,
                                         uint32_t *tags, uint32_t n,
                                         kmrp_recover_report *rep)
{
    kmrp_status st;
    uint32_t i;
    kmrp_endian e = KMRP_ENDIAN_LE;

    st = ensure_dir(s);
    if (st != KMRP_OK)
        return st;

    kmrp_section_dir_clear(s->dir);

    if (len >= KMRP_HEADER_SIZE) {
        kmrp_file_header hdr;
        if (kmrp_parse_header_bytes(data, len, &e, &hdr, NULL) == KMRP_OK)
            s->dir->endian = e;
        else
            s->dir->endian = kmrp_detect_endian(data, len);
    } else {
        s->dir->endian = e;
    }

    for (i = 0; i < n && s->dir->count < KMRP_MAX_SECTIONS; i++) {
        kmrp_sect_ent *ent;
        size_t next = (i + 1u < n) ? offs[i + 1u] : len;
        size_t plen;

        /* Skip FOOT tag embedded at end if already covered. */
        plen = guess_payload_len(tags[i], data, len, offs[i], next);
        if (plen == 0u && tags[i] != KMRP_TAG_STRT)
            continue;

        ent = &s->dir->entries[s->dir->count];
        memset(ent, 0, sizeof(*ent));
        ent->tag = tags[i];
        ent->offset = offs[i] + 4u; /* soft: payload after ASCII tag */
        ent->length = (uint32_t)plen;
        if (tags[i] == KMRP_TAG_WLOG)
            ent->record_count = (uint32_t)(plen / KMRP_WIRE_WORKLOG);
        else if (tags[i] == KMRP_TAG_FCOD)
            ent->record_count = (uint32_t)(plen / KMRP_WIRE_FAULT);
        else if (tags[i] == KMRP_TAG_PART)
            ent->record_count = (uint32_t)(plen / KMRP_WIRE_PART);
        else if (tags[i] == KMRP_TAG_XRIF)
            ent->record_count = (uint32_t)(plen / KMRP_WIRE_XREF);
        else if (tags[i] == KMRP_TAG_EXTN)
            ent->record_count = (uint32_t)(plen / KMRP_WIRE_EXT);
        else if (tags[i] == KMRP_TAG_IDX1)
            ent->record_count = (uint32_t)(plen / KMRP_WIRE_INDEX);
        else
            ent->record_count = (plen > 0u) ? 1u : 0u;

        if (!kmrp_section_dir_range_ok(ent, len)) {
            if (rep)
                rep->warnings += 1u;
            continue;
        }

        s->dir->count += 1u;
        if (rep)
            rep->sections_rebuilt += 1u;
    }

    s->dir->table_off = 0u;
    s->dir->table_bytes = 0u;
    s->dir->validated = 0;
    return KMRP_OK;
}

static kmrp_status soft_decode_sections(kmrp_session *s,
                                        kmrp_recover_report *rep)
{
    static const uint32_t order[] = {
        KMRP_TAG_STRT, KMRP_TAG_ACFT, KMRP_TAG_META, KMRP_TAG_WLOG,
        KMRP_TAG_FCOD, KMRP_TAG_PART, KMRP_TAG_XRIF, KMRP_TAG_SENS,
        KMRP_TAG_EXTN, KMRP_TAG_IDX1
    };
    kmrp_status st;
    size_t i;

    st = ensure_decoder(s);
    if (st != KMRP_OK)
        return st;

    if (!s->strtab) {
        s->strtab = kmrp_strtab_create();
        if (!s->strtab)
            return KMRP_ERR_NOMEM;
    }

    kmrp_decoder_set_endian(s->decoder, s->dir ? s->dir->endian
                                               : KMRP_ENDIAN_LE);

    for (i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
        const kmrp_sect_ent *e;
        const uint8_t *blob;
        uint32_t before;

        if (!s->dir)
            break;
        e = kmrp_section_dir_find(s->dir, order[i]);
        if (!e || e->length == 0u)
            continue;
        if (!kmrp_section_dir_range_ok(e, s->package.len)) {
            if (rep)
                rep->warnings += 1u;
            continue;
        }

        blob = s->package.data + e->offset;
        before = (uint32_t)s->stats.records_decoded;
        kmrp_decoder_reset(s->decoder);
        st = kmrp_decoder_decode_section(s->decoder, s, order[i], blob,
                                         e->length, e->record_count);
        if (st != KMRP_OK) {
            /* Soft path: keep going after a bad section. */
            if (rep)
                rep->warnings += 1u;
            kmrp_diag_clear(&s->diag);
            continue;
        }
        if (rep) {
            uint32_t delta =
                (uint32_t)(s->stats.records_decoded - before);
            rep->records_recovered += delta;
        }
        kmrp_session_emit(s, KMRP_EV_SECTION, order[i], e->record_count);
    }

    return KMRP_OK;
}

kmrp_status kmrp_recover_from_bytes_ex(kmrp_session *s, const uint8_t *data,
                                       size_t len, kmrp_recover_report *rep)
{
    uint32_t offs[KMRP_MAX_SECTIONS];
    uint32_t tags[KMRP_MAX_SECTIONS];
    uint32_t n;
    kmrp_status st;
    int soft = 0;

    if (!s || !data)
        return KMRP_ERR_STATE;
    if (len == 0u)
        return KMRP_ERR_RANGE;

    if (rep)
        kmrp_recover_report_clear(rep);

    /* Load / replace package buffer. */
    st = kmrp_owned_buf_assign_copy(&s->package, data, len);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, 0u, 0u, 0u, "recover copy failed");
        return st;
    }

    kmrp_slab_reset(&s->slab);
    clear_session_tables(s);
    if (s->strtab)
        kmrp_strtab_reset(s->strtab);
    s->open = 1;
    s->epoch += 1u;
    if (s->epoch == 0u)
        s->epoch = 1u;
    s->stats.bytes_read += (uint64_t)len;
    s->stats.repairs += 1u;

    /* Attempt normal framing/parse first unless soft recovery is forced. */
    if (!(s->opts.flags & KMRP_OPT_F_RECOVER_SOFT)) {
        kmrp_endian e;
        kmrp_file_header hdr;
        st = kmrp_parse_header_bytes(s->package.data, s->package.len, &e, &hdr,
                                     &s->diag);
        if (st == KMRP_OK) {
            if (hdr.version == KMRP_VERSION_LEGACY)
                s->legacy = 1;
            (void)e;
            st = kmrp_parse_package(s);
            if (st == KMRP_OK) {
                if (rep) {
                    rep->used_soft_path = 0;
                    rep->records_recovered =
                        (uint32_t)s->stats.records_decoded;
                    rep->sections_rebuilt = hdr.section_count;
                }
                kmrp_observer_recover(s, hdr.section_count, s->worklog_len);
                return KMRP_OK;
            }
            /* Fall through to soft tag scan. */
            kmrp_slab_reset(&s->slab);
            clear_session_tables(s);
            if (s->strtab)
                kmrp_strtab_reset(s->strtab);
        }
        soft = 1;
    } else {
        soft = 1;
    }

    n = kmrp_recover_scan_tags(s->package.data, s->package.len, offs, tags,
                               KMRP_MAX_SECTIONS);
    if (rep) {
        rep->tags_found = n;
        rep->used_soft_path = soft;
        if (n == 0u)
            rep->skipped_bytes = (uint32_t)((len > 0xffffffffu)
                                                ? 0xffffffffu
                                                : len);
    }

    if (n == 0u) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RECOVER, 0u, 0u, 0u,
                      "no recoverable section tags found");
        return KMRP_ERR_RECOVER;
    }

    st = rebuild_dir_from_scan(s, s->package.data, s->package.len, offs, tags,
                               n, rep);
    if (st != KMRP_OK)
        return st;

    st = soft_decode_sections(s, rep);
    if (st != KMRP_OK)
        return st;

    kmrp_observer_recover(s, n, s->worklog_len);
    if (s->worklog_len == 0u && s->fault_len == 0u && s->part_len == 0u &&
        !kmrp_slab_handle_live(&s->slab, s->aircraft)) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RECOVER, 0u, 0u, 0u,
                      "soft recovery produced no records");
        return KMRP_ERR_RECOVER;
    }

    return KMRP_OK;
}

kmrp_status kmrp_recover_from_bytes(kmrp_session *s, const uint8_t *data,
                                    size_t len)
{
    return kmrp_recover_from_bytes_ex(s, data, len, NULL);
}

kmrp_status kmrp_recover_package(kmrp_session *s, const uint8_t *data,
                                 size_t len)
{
    return kmrp_recover_from_bytes(s, data, len);
}
