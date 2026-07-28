#include "section_dir.h"

#include "endian_codec.h"
#include "util.h"

#include <string.h>

static uint32_t kmrp_tag_bit(uint32_t tag)
{
    switch (tag) {
    case KMRP_TAG_STRT: return 1u << 0;
    case KMRP_TAG_ACFT: return 1u << 1;
    case KMRP_TAG_WLOG: return 1u << 2;
    case KMRP_TAG_FCOD: return 1u << 3;
    case KMRP_TAG_PART: return 1u << 4;
    case KMRP_TAG_XRIF: return 1u << 5;
    case KMRP_TAG_SENS: return 1u << 6;
    case KMRP_TAG_META: return 1u << 7;
    case KMRP_TAG_IDX1: return 1u << 8;
    case KMRP_TAG_EXTN: return 1u << 9;
    case KMRP_TAG_FOOT: return 1u << 10;
    default:            return 0u;
    }
}

int kmrp_section_tag_priority(uint32_t tag)
{
    switch (tag) {
    case KMRP_TAG_STRT: return 10;
    case KMRP_TAG_ACFT: return 20;
    case KMRP_TAG_META: return 21;
    case KMRP_TAG_WLOG: return 30;
    case KMRP_TAG_FCOD: return 31;
    case KMRP_TAG_PART: return 32;
    case KMRP_TAG_XRIF: return 40;
    case KMRP_TAG_SENS: return 50;
    case KMRP_TAG_EXTN: return 51;
    case KMRP_TAG_IDX1: return 52;
    case KMRP_TAG_FOOT: return 90;
    default:            return 80;
    }
}

void kmrp_section_dir_init(kmrp_section_dir *dir)
{
    if (!dir)
        return;
    memset(dir, 0, sizeof(*dir));
}

void kmrp_section_dir_clear(kmrp_section_dir *dir)
{
    kmrp_section_dir_init(dir);
}

int kmrp_section_dir_range_ok(const kmrp_sect_ent *ent, size_t pkg_len)
{
    uint32_t end;

    if (!ent)
        return 0;
    if (ent->length == 0u)
        return 1;
    if (kmrp_overflow_add_u32(ent->offset, ent->length, &end))
        return 0;
    if ((size_t)end > pkg_len)
        return 0;
    return 1;
}

static int ranges_overlap(uint32_t a0, uint32_t a1, uint32_t b0, uint32_t b1)
{
    /* Half-open intervals [a0,a1) and [b0,b1). */
    if (a0 >= a1 || b0 >= b1)
        return 0;
    return a0 < b1 && b0 < a1;
}

kmrp_status kmrp_section_dir_parse(kmrp_section_dir *dir, const uint8_t *pkg,
                                   size_t pkg_len, const kmrp_file_header *hdr,
                                   kmrp_endian endian, kmrp_diag *diag)
{
    uint32_t i;
    uint32_t table_bytes;
    uint32_t table_end;

    if (!dir || !pkg || !hdr)
        return KMRP_ERR_STATE;

    kmrp_section_dir_clear(dir);
    dir->endian = endian;

    if (hdr->section_count == 0u) {
        kmrp_diag_set(diag, KMRP_ERR_SECTION, 0u, 0u, hdr->section_off,
                      "section directory is empty");
        return KMRP_ERR_SECTION;
    }
    if (hdr->section_count > KMRP_MAX_SECTIONS) {
        kmrp_diag_set(diag, KMRP_ERR_SECTION, 0u, 0u, hdr->section_off,
                      "section_count %u exceeds max %u",
                      hdr->section_count, KMRP_MAX_SECTIONS);
        return KMRP_ERR_SECTION;
    }

    if (kmrp_overflow_mul_u32(hdr->section_count, KMRP_SECT_ENT_SIZE,
                              &table_bytes)) {
        kmrp_diag_set(diag, KMRP_ERR_RANGE, 0u, 0u, hdr->section_off,
                      "section table size overflow");
        return KMRP_ERR_RANGE;
    }
    if (kmrp_overflow_add_u32(hdr->section_off, table_bytes, &table_end)) {
        kmrp_diag_set(diag, KMRP_ERR_RANGE, 0u, 0u, hdr->section_off,
                      "section table end overflow");
        return KMRP_ERR_RANGE;
    }
    if ((size_t)table_end > pkg_len) {
        kmrp_diag_set(diag, KMRP_ERR_RANGE, 0u, 0u, hdr->section_off,
                      "section table extends past package (%u > %zu)",
                      table_end, pkg_len);
        return KMRP_ERR_RANGE;
    }
    if (hdr->section_off < KMRP_HEADER_SIZE) {
        kmrp_diag_set(diag, KMRP_ERR_FORMAT, 0u, 0u, hdr->section_off,
                      "section table overlaps file header");
        return KMRP_ERR_FORMAT;
    }

    dir->table_off = hdr->section_off;
    dir->table_bytes = table_bytes;
    dir->count = hdr->section_count;

    for (i = 0; i < dir->count; i++) {
        const uint8_t *row = pkg + hdr->section_off +
                             (size_t)i * KMRP_SECT_ENT_SIZE;
        kmrp_status st = kmrp_decode_sect_ent(endian, row, KMRP_SECT_ENT_SIZE,
                                              &dir->entries[i]);
        if (st != KMRP_OK) {
            kmrp_diag_set(diag, st, 0u, i, hdr->section_off,
                          "failed to decode section entry %u", i);
            return st;
        }
        dir->present_mask |= kmrp_tag_bit(dir->entries[i].tag);
    }

    return kmrp_section_dir_validate(dir, pkg_len, diag);
}

kmrp_status kmrp_section_dir_validate(kmrp_section_dir *dir, size_t pkg_len,
                                      kmrp_diag *diag)
{
    uint32_t i;
    int saw_strt = 0;
    int saw_foot = 0;

    if (!dir)
        return KMRP_ERR_STATE;

    for (i = 0; i < dir->count; i++) {
        const kmrp_sect_ent *e = &dir->entries[i];

        if (!kmrp_tag_is_known(e->tag)) {
            kmrp_diag_set(diag, KMRP_ERR_SECTION, e->tag, i, e->offset,
                          "unknown section tag 0x%08x at index %u", e->tag, i);
            return KMRP_ERR_SECTION;
        }

        if (!kmrp_section_dir_range_ok(e, pkg_len)) {
            kmrp_diag_set(diag, KMRP_ERR_RANGE, e->tag, i, e->offset,
                          "section 0x%08x range [%u,%u) outside package",
                          e->tag, e->offset, e->offset + e->length);
            return KMRP_ERR_RANGE;
        }

        /* Section payloads must not overlap the directory table itself. */
        if (e->tag != KMRP_TAG_FOOT && e->length > 0u) {
            uint32_t e_end = e->offset + e->length;
            uint32_t t0 = dir->table_off;
            uint32_t t1 = dir->table_off + dir->table_bytes;
            if (ranges_overlap(e->offset, e_end, t0, t1)) {
                kmrp_diag_set(diag, KMRP_ERR_FORMAT, e->tag, i, e->offset,
                              "section 0x%08x overlaps directory table",
                              e->tag);
                return KMRP_ERR_FORMAT;
            }
            if (e->offset < KMRP_HEADER_SIZE) {
                kmrp_diag_set(diag, KMRP_ERR_FORMAT, e->tag, i, e->offset,
                              "section 0x%08x overlaps file header", e->tag);
                return KMRP_ERR_FORMAT;
            }
        }

        if (e->tag == KMRP_TAG_STRT)
            saw_strt = 1;
        if (e->tag == KMRP_TAG_FOOT)
            saw_foot = 1;

        /* Reasonable record_count vs length sanity for fixed-size tables. */
        if (e->record_count > 0u && e->length > 0u) {
            uint32_t wire = 0u;
            switch (e->tag) {
            case KMRP_TAG_WLOG: wire = KMRP_WIRE_WORKLOG; break;
            case KMRP_TAG_FCOD: wire = KMRP_WIRE_FAULT; break;
            case KMRP_TAG_PART: wire = KMRP_WIRE_PART; break;
            case KMRP_TAG_XRIF: wire = KMRP_WIRE_XREF; break;
            case KMRP_TAG_EXTN: wire = KMRP_WIRE_EXT; break;
            case KMRP_TAG_IDX1: wire = KMRP_WIRE_INDEX; break;
            case KMRP_TAG_ACFT: wire = KMRP_WIRE_AIRCRAFT; break;
            case KMRP_TAG_META: wire = KMRP_WIRE_META; break;
            default: break;
            }
            if (wire != 0u) {
                uint32_t need;
                uint32_t min_wire = wire;
                /* Legacy worklogs are 40 bytes; accept either packing. */
                if (e->tag == KMRP_TAG_WLOG)
                    min_wire = 40u;
                if (kmrp_overflow_mul_u32(e->record_count, min_wire, &need) ||
                    need > e->length) {
                    kmrp_diag_set(diag, KMRP_ERR_FORMAT, e->tag, i, e->offset,
                                  "record_count %u does not fit section length %u",
                                  e->record_count, e->length);
                    return KMRP_ERR_FORMAT;
                }
            }
            if (e->tag == KMRP_TAG_WLOG && e->record_count > KMRP_MAX_WORKLOG) {
                kmrp_diag_set(diag, KMRP_ERR_FULL, e->tag, i, e->offset,
                              "worklog count %u exceeds max", e->record_count);
                return KMRP_ERR_FULL;
            }
            if (e->tag == KMRP_TAG_FCOD && e->record_count > KMRP_MAX_FAULTS) {
                kmrp_diag_set(diag, KMRP_ERR_FULL, e->tag, i, e->offset,
                              "fault count %u exceeds max", e->record_count);
                return KMRP_ERR_FULL;
            }
            if (e->tag == KMRP_TAG_PART && e->record_count > KMRP_MAX_PARTS) {
                kmrp_diag_set(diag, KMRP_ERR_FULL, e->tag, i, e->offset,
                              "part count %u exceeds max", e->record_count);
                return KMRP_ERR_FULL;
            }
            if (e->tag == KMRP_TAG_XRIF && e->record_count > KMRP_MAX_XREFS) {
                kmrp_diag_set(diag, KMRP_ERR_FULL, e->tag, i, e->offset,
                              "xref count %u exceeds max", e->record_count);
                return KMRP_ERR_FULL;
            }
            if (e->tag == KMRP_TAG_SENS && e->record_count > KMRP_MAX_SENSORS) {
                kmrp_diag_set(diag, KMRP_ERR_FULL, e->tag, i, e->offset,
                              "sensor count %u exceeds max", e->record_count);
                return KMRP_ERR_FULL;
            }
        }
    }

    if (!saw_strt) {
        kmrp_diag_set(diag, KMRP_ERR_SECTION, KMRP_TAG_STRT, 0u, 0u,
                      "required STRT section missing");
        return KMRP_ERR_SECTION;
    }
    if (!saw_foot) {
        kmrp_diag_set(diag, KMRP_ERR_SECTION, KMRP_TAG_FOOT, 0u, 0u,
                      "required FOOT section missing");
        return KMRP_ERR_SECTION;
    }

    {
        kmrp_status ost = kmrp_section_dir_check_overlaps(dir, 1, diag);
        if (ost != KMRP_OK)
            return ost;
    }

    dir->validated = 1;
    return KMRP_OK;
}

const kmrp_sect_ent *kmrp_section_dir_find(const kmrp_section_dir *dir,
                                           uint32_t tag)
{
    uint32_t i;
    if (!dir)
        return NULL;
    for (i = 0; i < dir->count; i++) {
        if (dir->entries[i].tag == tag)
            return &dir->entries[i];
    }
    return NULL;
}

const kmrp_sect_ent *kmrp_section_dir_at(const kmrp_section_dir *dir,
                                         uint32_t index)
{
    if (!dir || index >= dir->count)
        return NULL;
    return &dir->entries[index];
}

int kmrp_section_dir_has(const kmrp_section_dir *dir, uint32_t tag)
{
    return kmrp_section_dir_find(dir, tag) != NULL;
}

int kmrp_section_dir_count_tag(const kmrp_section_dir *dir, uint32_t tag)
{
    uint32_t i;
    int n = 0;
    if (!dir)
        return 0;
    for (i = 0; i < dir->count; i++) {
        if (dir->entries[i].tag == tag)
            n++;
    }
    return n;
}

kmrp_status kmrp_section_dir_foreach(const kmrp_section_dir *dir,
                                     kmrp_section_iter_fn fn, void *user)
{
    uint32_t i;
    if (!dir || !fn)
        return KMRP_ERR_STATE;
    for (i = 0; i < dir->count; i++) {
        int rc = fn(&dir->entries[i], i, user);
        if (rc != 0)
            return KMRP_ERR_AGAIN;
    }
    return KMRP_OK;
}

kmrp_status kmrp_section_dir_check_overlaps(const kmrp_section_dir *dir,
                                            int allow_footer_overlap,
                                            kmrp_diag *diag)
{
    uint32_t i, j;

    if (!dir)
        return KMRP_ERR_STATE;

    for (i = 0; i < dir->count; i++) {
        const kmrp_sect_ent *a = &dir->entries[i];
        uint32_t a_end;

        if (a->length == 0u)
            continue;
        if (allow_footer_overlap && a->tag == KMRP_TAG_FOOT)
            continue;
        if (kmrp_overflow_add_u32(a->offset, a->length, &a_end)) {
            kmrp_diag_set(diag, KMRP_ERR_RANGE, a->tag, i, a->offset,
                          "section end overflow during overlap check");
            return KMRP_ERR_RANGE;
        }

        for (j = i + 1u; j < dir->count; j++) {
            const kmrp_sect_ent *b = &dir->entries[j];
            uint32_t b_end;

            if (b->length == 0u)
                continue;
            if (allow_footer_overlap && b->tag == KMRP_TAG_FOOT)
                continue;
            if (kmrp_overflow_add_u32(b->offset, b->length, &b_end)) {
                kmrp_diag_set(diag, KMRP_ERR_RANGE, b->tag, j, b->offset,
                              "section end overflow during overlap check");
                return KMRP_ERR_RANGE;
            }
            if (ranges_overlap(a->offset, a_end, b->offset, b_end)) {
                kmrp_diag_set(diag, KMRP_ERR_FORMAT, a->tag, i, a->offset,
                              "sections 0x%08x and 0x%08x overlap",
                              a->tag, b->tag);
                return KMRP_ERR_FORMAT;
            }
        }
    }
    return KMRP_OK;
}

kmrp_status kmrp_section_dir_verify_crc(const kmrp_section_dir *dir,
                                        const uint8_t *pkg, size_t pkg_len,
                                        uint32_t tag, kmrp_diag *diag)
{
    const kmrp_sect_ent *e;
    uint32_t got;

    if (!dir || !pkg)
        return KMRP_ERR_STATE;

    e = kmrp_section_dir_find(dir, tag);
    if (!e) {
        kmrp_diag_set(diag, KMRP_ERR_NOTFOUND, tag, 0u, 0u,
                      "section 0x%08x not present for CRC check", tag);
        return KMRP_ERR_NOTFOUND;
    }
    if (e->crc32 == 0u)
        return KMRP_OK;
    if (!kmrp_section_dir_range_ok(e, pkg_len)) {
        kmrp_diag_set(diag, KMRP_ERR_RANGE, tag, 0u, e->offset,
                      "section CRC range invalid");
        return KMRP_ERR_RANGE;
    }

    got = kmrp_crc32(pkg + e->offset, e->length);
    if (got != e->crc32) {
        kmrp_diag_set(diag, KMRP_ERR_CHECKSUM, tag, 0u, e->offset,
                      "section CRC mismatch: got 0x%08x expect 0x%08x",
                      got, e->crc32);
        return KMRP_ERR_CHECKSUM;
    }
    return KMRP_OK;
}

kmrp_status kmrp_section_dir_verify_all_crc(const kmrp_section_dir *dir,
                                            const uint8_t *pkg, size_t pkg_len,
                                            kmrp_diag *diag)
{
    uint32_t i;
    if (!dir || !pkg)
        return KMRP_ERR_STATE;

    for (i = 0; i < dir->count; i++) {
        const kmrp_sect_ent *e = &dir->entries[i];
        uint32_t got;

        if (e->crc32 == 0u || e->length == 0u)
            continue;
        if (!kmrp_section_dir_range_ok(e, pkg_len)) {
            kmrp_diag_set(diag, KMRP_ERR_RANGE, e->tag, i, e->offset,
                          "invalid range during CRC sweep");
            return KMRP_ERR_RANGE;
        }
        got = kmrp_crc32(pkg + e->offset, e->length);
        if (got != e->crc32) {
            kmrp_diag_set(diag, KMRP_ERR_CHECKSUM, e->tag, i, e->offset,
                          "section[%u] CRC mismatch got 0x%08x expect 0x%08x",
                          i, got, e->crc32);
            return KMRP_ERR_CHECKSUM;
        }
    }
    return KMRP_OK;
}

uint32_t kmrp_section_dir_table_crc(const uint8_t *pkg, size_t pkg_len,
                                    const kmrp_file_header *hdr)
{
    uint32_t table_bytes;
    uint32_t end;

    if (!pkg || !hdr)
        return 0u;
    if (kmrp_overflow_mul_u32(hdr->section_count, KMRP_SECT_ENT_SIZE,
                              &table_bytes))
        return 0u;
    if (kmrp_overflow_add_u32(hdr->section_off, table_bytes, &end))
        return 0u;
    if ((size_t)end > pkg_len)
        return 0u;
    return kmrp_crc32(pkg + hdr->section_off, table_bytes);
}
