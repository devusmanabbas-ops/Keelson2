#include "kmrp_fixture.h"

#include "keelson/kmrp_types.h"
#include "../src/endian_codec.h"
#include "../src/legacy.h"
#include "../src/util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void kmrp_fixture_buf_init(kmrp_fixture_buf *b)
{
    if (!b)
        return;
    memset(b, 0, sizeof(*b));
}

void kmrp_fixture_buf_free(kmrp_fixture_buf *b)
{
    if (!b)
        return;
    free(b->data);
    memset(b, 0, sizeof(*b));
}

static int fb_reserve(kmrp_fixture_buf *b, size_t need)
{
    uint8_t *n;
    size_t cap;
    if (need <= b->cap)
        return 0;
    cap = b->cap ? b->cap : 256u;
    while (cap < need)
        cap *= 2u;
    n = (uint8_t *)realloc(b->data, cap);
    if (!n)
        return -1;
    b->data = n;
    b->cap = cap;
    return 0;
}

static int fb_append(kmrp_fixture_buf *b, const void *p, size_t n)
{
    if (fb_reserve(b, b->len + n) != 0)
        return -1;
    memcpy(b->data + b->len, p, n);
    b->len += n;
    return 0;
}

static int fb_append_u16(kmrp_fixture_buf *b, uint16_t v)
{
    uint8_t p[2];
    kmrp_write_u16_le(p, v);
    return fb_append(b, p, 2);
}

static int fb_append_u32(kmrp_fixture_buf *b, uint32_t v)
{
    uint8_t p[4];
    kmrp_write_u32_le(p, v);
    return fb_append(b, p, 4);
}

static int fb_append_u64(kmrp_fixture_buf *b, uint64_t v)
{
    uint8_t p[8];
    kmrp_write_u64_le(p, v);
    return fb_append(b, p, 8);
}

static uint32_t xorshift(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x ? x : 0xA5A5A5A5u;
    return *s;
}

static int append_str(kmrp_fixture_buf *b, const char *s)
{
    size_t n = strlen(s);
    if (n > 0xffffu)
        return -1;
    if (fb_append_u16(b, (uint16_t)n) != 0)
        return -1;
    return fb_append(b, s, n);
}

typedef struct sect_plan {
    uint32_t tag;
    uint32_t flags;
    uint32_t record_count;
    kmrp_fixture_buf body;
} sect_plan;

static void sect_init(sect_plan *sp, uint32_t tag, uint32_t count)
{
    memset(sp, 0, sizeof(*sp));
    sp->tag = tag;
    sp->record_count = count;
    kmrp_fixture_buf_init(&sp->body);
}

static void sect_free(sect_plan *sp)
{
    kmrp_fixture_buf_free(&sp->body);
}

int kmrp_fixture_build(kmrp_fixture_buf *out, uint32_t worklogs,
                       uint32_t faults, uint32_t parts, uint32_t xrefs,
                       int include_sensors, int include_ext, int include_idx,
                       int legacy, uint32_t seed)
{
    sect_plan plans[16];
    uint32_t nplans = 0;
    uint32_t i;
    uint32_t rng = seed ? seed : 0xC0FFEEu;
    uint8_t hdr[KMRP_HEADER_SIZE];
    uint32_t section_off;
    size_t cursor;
    uint64_t pkg_id = 0x4B4D525000000001ull ^ (uint64_t)seed;

    if (!out)
        return -1;
    kmrp_fixture_buf_init(out);

    /* STRT */
    {
        char tmp[64];
        sect_init(&plans[nplans], KMRP_TAG_STRT, 0);
        fb_append_u32(&plans[nplans].body, 12u);
        append_str(&plans[nplans].body, "N12345");
        append_str(&plans[nplans].body, "B737-800");
        append_str(&plans[nplans].body, "SN-88991");
        append_str(&plans[nplans].body, "NORTHSTAR");
        append_str(&plans[nplans].body, "HANGAR-B");
        append_str(&plans[nplans].body, "TECH-42");
        append_str(&plans[nplans].body, "Replace bleed valve");
        append_str(&plans[nplans].body, "ATA-36");
        append_str(&plans[nplans].body, "FC-2210");
        append_str(&plans[nplans].body, "Bleed overpressure");
        append_str(&plans[nplans].body, "PN-9981A");
        snprintf(tmp, sizeof(tmp), "LOT-%u", seed & 0xffffu);
        append_str(&plans[nplans].body, tmp);
        plans[nplans].record_count = 12u;
        nplans++;
    }

    /* ACFT */
    {
        sect_init(&plans[nplans], KMRP_TAG_ACFT, 1);
        fb_append_u32(&plans[nplans].body, 0); /* tail */
        fb_append_u32(&plans[nplans].body, 1); /* type */
        fb_append_u32(&plans[nplans].body, 2); /* serial */
        fb_append_u32(&plans[nplans].body, 3); /* operator */
        fb_append_u16(&plans[nplans].body, 36);
        fb_append_u16(&plans[nplans].body, 7);
        fb_append_u32(&plans[nplans].body, 41230);
        fb_append_u32(&plans[nplans].body, 18820);
        fb_append_u32(&plans[nplans].body, 1700000000u);
        fb_append_u32(&plans[nplans].body, 0);
        nplans++;
    }

    /* META — 36-byte wire: six u32, 4 pad, u64 */
    {
        sect_init(&plans[nplans], KMRP_TAG_META, 1);
        fb_append_u32(&plans[nplans].body, 4);
        fb_append_u32(&plans[nplans].body, 5);
        fb_append_u32(&plans[nplans].body, 5);
        fb_append_u32(&plans[nplans].body, 6);
        fb_append_u32(&plans[nplans].body, legacy ? 1u : 2u);
        fb_append_u32(&plans[nplans].body, 0);
        fb_append_u32(&plans[nplans].body, 0); /* pad */
        fb_append_u64(&plans[nplans].body, pkg_id);
        nplans++;
    }

    /* WLOG */
    {
        uint32_t wsize = legacy ? KMRP_WIRE_WORKLOG_V1 : 48u;
        sect_init(&plans[nplans], KMRP_TAG_WLOG, worklogs);
        for (i = 0; i < worklogs; i++) {
            uint8_t row[48];
            memset(row, 0, sizeof(row));
            kmrp_write_u32_le(row + 0, i + 1u);
            kmrp_write_u32_le(row + 4, 4u);
            kmrp_write_u32_le(row + 8, 5u);
            kmrp_write_u32_le(row + 12, 6u);
            kmrp_write_u32_le(row + 16, 7u);
            kmrp_write_u32_le(row + 20, 1700000100u + i);
            kmrp_write_u32_le(row + 24, 1700000800u + i);
            kmrp_write_u16_le(row + 28, (uint16_t)(1u + (i % 3u)));
            kmrp_write_u16_le(row + 30, (uint16_t)(1u + (i % 5u)));
            kmrp_write_u32_le(row + 32, 100u + i * 10u);
            kmrp_write_u32_le(row + 36, xorshift(&rng) & 0xffu);
            if (!legacy) {
                kmrp_write_u32_le(row + 40, 0);
                kmrp_write_u32_le(row + 44, 0);
            }
            fb_append(&plans[nplans].body, row, wsize);
        }
        nplans++;
    }

    /* FCOD */
    {
        sect_init(&plans[nplans], KMRP_TAG_FCOD, faults);
        for (i = 0; i < faults; i++) {
            fb_append_u32(&plans[nplans].body, 100u + i);
            fb_append_u32(&plans[nplans].body, 8u);
            fb_append_u32(&plans[nplans].body, 9u);
            fb_append_u32(&plans[nplans].body, 1u);
            fb_append_u32(&plans[nplans].body, 1700000000u + i);
            fb_append_u16(&plans[nplans].body, (uint16_t)(i % 4u));
            fb_append_u16(&plans[nplans].body, (uint16_t)(i % 3u));
            fb_append_u32(&plans[nplans].body, (worklogs ? (i % worklogs) + 1u : 0u));
            fb_append_u32(&plans[nplans].body, 0);
        }
        nplans++;
    }

    /* PART */
    {
        sect_init(&plans[nplans], KMRP_TAG_PART, parts);
        for (i = 0; i < parts; i++) {
            fb_append_u32(&plans[nplans].body, 200u + i);
            fb_append_u32(&plans[nplans].body, 10u);
            fb_append_u32(&plans[nplans].body, 2u);
            fb_append_u32(&plans[nplans].body, 11u);
            fb_append_u32(&plans[nplans].body, 3u);
            fb_append_u32(&plans[nplans].body, 100u + i);
            fb_append_u16(&plans[nplans].body, 1);
            fb_append_u16(&plans[nplans].body, 1);
            fb_append_u32(&plans[nplans].body, 1700000500u + i);
            fb_append_u32(&plans[nplans].body, 0);
        }
        nplans++;
    }

    /* XRIF */
    {
        sect_init(&plans[nplans], KMRP_TAG_XRIF, xrefs);
        for (i = 0; i < xrefs; i++) {
            uint16_t kind = (uint16_t)(1u + (i % 3u));
            uint32_t left = 1u;
            uint32_t right = 100u;
            if (kind == KMRP_XREF_WORK_FAULT && worklogs && faults) {
                left = (i % worklogs) + 1u;
                right = 100u + (i % faults);
            } else if (kind == KMRP_XREF_WORK_PART && worklogs && parts) {
                left = (i % worklogs) + 1u;
                right = 200u + (i % parts);
            } else if (faults && parts) {
                left = 100u + (i % faults);
                right = 200u + (i % parts);
            }
            fb_append_u32(&plans[nplans].body, 300u + i);
            fb_append_u16(&plans[nplans].body, kind);
            fb_append_u16(&plans[nplans].body, 0);
            fb_append_u32(&plans[nplans].body, left);
            fb_append_u32(&plans[nplans].body, right);
            fb_append_u32(&plans[nplans].body, 6u);
            fb_append_u32(&plans[nplans].body, 50u + i);
        }
        nplans++;
    }

    if (include_sensors) {
        int16_t samples[16];
        sect_init(&plans[nplans], KMRP_TAG_SENS, 1);
        for (i = 0; i < 16; i++)
            samples[i] = (int16_t)(1000 + (int)i * 3);
        fb_append_u32(&plans[nplans].body, 400u);
        fb_append_u32(&plans[nplans].body, 7u);
        fb_append_u32(&plans[nplans].body, 7u);
        fb_append_u32(&plans[nplans].body, 16u);
        fb_append_u32(&plans[nplans].body, 32u);
        fb_append_u32(&plans[nplans].body, 1700000600u);
        fb_append_u16(&plans[nplans].body, 1);
        fb_append_u16(&plans[nplans].body, 0);
        fb_append_u32(&plans[nplans].body, worklogs ? 1u : 0u);
        fb_append(&plans[nplans].body, samples, sizeof(samples));
        nplans++;
    }

    if (include_ext) {
        sect_init(&plans[nplans], KMRP_TAG_EXTN, 2);
        for (i = 0; i < 2; i++) {
            fb_append_u32(&plans[nplans].body, 500u + i);
            fb_append_u32(&plans[nplans].body, 6u);
            fb_append_u32(&plans[nplans].body, 0);
            fb_append_u32(&plans[nplans].body, 0);
            fb_append_u32(&plans[nplans].body, (uint32_t)KMRP_REC_WORKLOG);
            fb_append_u32(&plans[nplans].body, worklogs ? 1u : 0u);
            fb_append_u32(&plans[nplans].body, 0);
        }
        nplans++;
    }

    if (include_idx) {
        sect_init(&plans[nplans], KMRP_TAG_IDX1, worklogs);
        for (i = 0; i < worklogs; i++) {
            fb_append_u32(&plans[nplans].body, (uint32_t)KMRP_REC_WORKLOG);
            fb_append_u32(&plans[nplans].body, i + 1u);
            fb_append_u32(&plans[nplans].body, KMRP_TAG_WLOG);
            fb_append_u32(&plans[nplans].body, i * (legacy ? 40u : 48u));
            fb_append_u32(&plans[nplans].body, 0);
        }
        nplans++;
    }

    /* FOOT section body — also trailed at package end for readers. */
    {
        uint8_t foot[KMRP_FOOTER_SIZE];
        memset(foot, 0, sizeof(foot));
        kmrp_write_u32_le(foot + 0, KMRP_TAG_FOOT);
        kmrp_write_u32_le(foot + 4, 0);
        /* body/section CRC filled after layout */
        kmrp_write_u64_le(foot + 16, pkg_id);
        sect_init(&plans[nplans], KMRP_TAG_FOOT, 1);
        fb_append(&plans[nplans].body, foot, sizeof(foot));
        nplans++;
    }

    /* Layout: header + section table + bodies */
    section_off = KMRP_HEADER_SIZE;
    cursor = (size_t)section_off + (size_t)nplans * KMRP_SECT_ENT_SIZE;

    memset(hdr, 0, sizeof(hdr));
    hdr[0] = KMRP_MAGIC_0;
    hdr[1] = KMRP_MAGIC_1;
    hdr[2] = KMRP_MAGIC_2;
    hdr[3] = KMRP_MAGIC_3;
    kmrp_write_u16_le(hdr + 4, legacy ? KMRP_VERSION_LEGACY : KMRP_VERSION_CURRENT);
    kmrp_write_u16_le(hdr + 6, 0xFFFEu);
    kmrp_write_u32_le(hdr + 8, 0);
    kmrp_write_u32_le(hdr + 16, nplans);
    kmrp_write_u32_le(hdr + 20, section_off);
    kmrp_write_u64_le(hdr + 24, pkg_id);
    kmrp_write_u32_le(hdr + 32, 1700000000u);

    if (fb_append(out, hdr, sizeof(hdr)) != 0)
        goto fail;

    /* Placeholder section table */
    {
        uint8_t zeros[KMRP_SECT_ENT_SIZE];
        memset(zeros, 0, sizeof(zeros));
        for (i = 0; i < nplans; i++) {
            if (fb_append(out, zeros, sizeof(zeros)) != 0)
                goto fail;
        }
    }

    for (i = 0; i < nplans; i++) {
        uint8_t ent[KMRP_SECT_ENT_SIZE];
        uint32_t crc = kmrp_crc32(plans[i].body.data, plans[i].body.len);
        memset(ent, 0, sizeof(ent));
        kmrp_write_u32_le(ent + 0, plans[i].tag);
        kmrp_write_u32_le(ent + 4, plans[i].flags);
        kmrp_write_u32_le(ent + 8, (uint32_t)cursor);
        kmrp_write_u32_le(ent + 12, (uint32_t)plans[i].body.len);
        kmrp_write_u32_le(ent + 16, plans[i].record_count);
        kmrp_write_u32_le(ent + 20, crc);
        memcpy(out->data + section_off + i * KMRP_SECT_ENT_SIZE, ent,
               sizeof(ent));
        if (fb_append(out, plans[i].body.data, plans[i].body.len) != 0)
            goto fail;
        cursor += plans[i].body.len;
    }

    /* Patch FOOT body CRCs and total_bytes now that layout is known. */
    {
        uint32_t foot_off = 0;
        uint8_t *fp;
        uint32_t body_crc;
        uint32_t sect_crc;
        size_t body_len;

        for (i = 0; i < nplans; i++) {
            if (plans[i].tag == KMRP_TAG_FOOT) {
                uint8_t *ent = out->data + section_off + i * KMRP_SECT_ENT_SIZE;
                foot_off = kmrp_read_u32_le(ent + 8);
                /* Optional section payload CRC left zero for FOOT itself. */
                kmrp_write_u32_le(ent + 20, 0);
                break;
            }
        }
        if (foot_off == 0 || foot_off + KMRP_FOOTER_SIZE > out->len)
            goto fail;
        fp = out->data + foot_off;

        body_len = (size_t)foot_off - KMRP_HEADER_SIZE;
        body_crc = kmrp_crc32(out->data + KMRP_HEADER_SIZE, body_len);
        sect_crc = kmrp_crc32(out->data + section_off,
                              (size_t)nplans * KMRP_SECT_ENT_SIZE);

        kmrp_write_u32_le(fp + 8, body_crc);
        kmrp_write_u32_le(fp + 12, sect_crc);
        kmrp_write_u32_le(fp + 24, (uint32_t)out->len);
    }

    /* header CRC over header with crc field zeroed */
    {
        uint8_t tmp[KMRP_HEADER_SIZE];
        uint32_t hcrc;
        memcpy(tmp, out->data, KMRP_HEADER_SIZE);
        tmp[12] = tmp[13] = tmp[14] = tmp[15] = 0;
        hcrc = kmrp_crc32(tmp, KMRP_HEADER_SIZE);
        kmrp_write_u32_le(out->data + 12, hcrc);
    }

    for (i = 0; i < nplans; i++)
        sect_free(&plans[i]);
    return 0;

fail:
    for (i = 0; i < nplans; i++)
        sect_free(&plans[i]);
    kmrp_fixture_buf_free(out);
    return -1;
}

int kmrp_fixture_make_extn_blob(kmrp_fixture_buf *out, uint32_t nrecs,
                                uint32_t seed)
{
    uint32_t i;
    uint32_t rng = seed ? seed : 1u;
    if (!out)
        return -1;
    kmrp_fixture_buf_init(out);
    for (i = 0; i < nrecs; i++) {
        if (fb_append_u32(out, 9000u + i) != 0)
            return -1;
        if (fb_append_u32(out, 6u) != 0)
            return -1;
        if (fb_append_u32(out, 0) != 0)
            return -1;
        if (fb_append_u32(out, 0) != 0)
            return -1;
        if (fb_append_u32(out, (uint32_t)KMRP_REC_WORKLOG) != 0)
            return -1;
        if (fb_append_u32(out, 1u) != 0)
            return -1;
        if (fb_append_u32(out, xorshift(&rng) & 0xffu) != 0)
            return -1;
    }
    return 0;
}
