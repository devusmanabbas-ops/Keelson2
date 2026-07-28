#include "package_reader.h"

#include "endian_codec.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void kmrp_owned_buf_init(kmrp_owned_buf *b)
{
    if (!b)
        return;
    memset(b, 0, sizeof(*b));
}

void kmrp_owned_buf_clear(kmrp_owned_buf *b)
{
    if (!b)
        return;
    if (b->owned && b->data)
        free(b->data);
    memset(b, 0, sizeof(*b));
}

kmrp_status kmrp_owned_buf_assign_copy(kmrp_owned_buf *b, const uint8_t *data,
                                       size_t len)
{
    uint8_t *nb;

    if (!b)
        return KMRP_ERR_STATE;
    if (!data && len > 0u)
        return KMRP_ERR_STATE;

    kmrp_owned_buf_clear(b);
    if (len == 0u)
        return KMRP_OK;

    nb = (uint8_t *)malloc(len);
    if (!nb)
        return KMRP_ERR_NOMEM;
    memcpy(nb, data, len);
    b->data = nb;
    b->len = len;
    b->cap = len;
    b->owned = 1;
    return KMRP_OK;
}

kmrp_status kmrp_owned_buf_adopt(kmrp_owned_buf *b, uint8_t *data, size_t len,
                                 size_t cap)
{
    if (!b)
        return KMRP_ERR_STATE;
    kmrp_owned_buf_clear(b);
    b->data = data;
    b->len = len;
    b->cap = cap >= len ? cap : len;
    b->owned = 1;
    return KMRP_OK;
}

kmrp_status kmrp_owned_buf_load_file(kmrp_owned_buf *b, const char *path,
                                     kmrp_diag *diag)
{
    FILE *fp;
    long sz;
    uint8_t *buf;
    size_t nread;

    if (!b || !path) {
        kmrp_diag_set(diag, KMRP_ERR_STATE, 0u, 0u, 0u, "invalid load args");
        return KMRP_ERR_STATE;
    }

    kmrp_owned_buf_clear(b);

    fp = fopen(path, "rb");
    if (!fp) {
        kmrp_diag_set(diag, KMRP_ERR_IO, 0u, 0u, 0u,
                      "failed to open '%s'", path);
        return KMRP_ERR_IO;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        kmrp_diag_set(diag, KMRP_ERR_IO, 0u, 0u, 0u,
                      "seek end failed for '%s'", path);
        return KMRP_ERR_IO;
    }
    sz = ftell(fp);
    if (sz < 0) {
        fclose(fp);
        kmrp_diag_set(diag, KMRP_ERR_IO, 0u, 0u, 0u,
                      "ftell failed for '%s'", path);
        return KMRP_ERR_IO;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        kmrp_diag_set(diag, KMRP_ERR_IO, 0u, 0u, 0u,
                      "seek set failed for '%s'", path);
        return KMRP_ERR_IO;
    }

    if ((size_t)sz < KMRP_HEADER_SIZE + KMRP_FOOTER_SIZE) {
        fclose(fp);
        kmrp_diag_set(diag, KMRP_ERR_FORMAT, 0u, 0u, 0u,
                      "file too small (%ld bytes)", sz);
        return KMRP_ERR_FORMAT;
    }

    buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) {
        fclose(fp);
        kmrp_diag_set(diag, KMRP_ERR_NOMEM, 0u, 0u, 0u,
                      "oom loading '%s' (%ld bytes)", path, sz);
        return KMRP_ERR_NOMEM;
    }

    nread = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    if (nread != (size_t)sz) {
        free(buf);
        kmrp_diag_set(diag, KMRP_ERR_IO, 0u, 0u, 0u,
                      "short read on '%s' (%zu of %ld)", path, nread, sz);
        return KMRP_ERR_IO;
    }

    return kmrp_owned_buf_adopt(b, buf, (size_t)sz, (size_t)sz);
}

kmrp_endian kmrp_detect_endian(const uint8_t *data, size_t len)
{
    uint16_t raw_le;
    uint16_t raw_be;
    kmrp_endian e;

    if (!data || len < 8u)
        return (kmrp_endian)0;

    /*
     * endian_marker sits at bytes 6..7. Try interpreting the two-byte field
     * as both LE and BE host reads of the marker value.
     */
    raw_le = kmrp_read_u16_le(data + 6);
    raw_be = kmrp_read_u16_be(data + 6);

    e = kmrp_endian_from_marker(raw_le);
    if (e == KMRP_ENDIAN_LE)
        return KMRP_ENDIAN_LE;

    e = kmrp_endian_from_marker(raw_be);
    if (e == KMRP_ENDIAN_BE)
        return KMRP_ENDIAN_BE;

    /* Marker stored in package endian: 0xFFFE LE or 0xFEFF BE as raw bytes. */
    if (data[6] == 0xfeu && data[7] == 0xffu)
        return KMRP_ENDIAN_LE;
    if (data[6] == 0xffu && data[7] == 0xfeu)
        return KMRP_ENDIAN_BE;

    return (kmrp_endian)0;
}

static int magic_ok(const uint8_t *p)
{
    return p[0] == (uint8_t)KMRP_MAGIC_0 &&
           p[1] == (uint8_t)KMRP_MAGIC_1 &&
           p[2] == (uint8_t)KMRP_MAGIC_2 &&
           p[3] == (uint8_t)KMRP_MAGIC_3;
}

kmrp_status kmrp_parse_header_bytes(const uint8_t *data, size_t len,
                                    kmrp_endian *endian_out,
                                    kmrp_file_header *hdr_out,
                                    kmrp_diag *diag)
{
    kmrp_endian e;
    kmrp_status st;
    kmrp_file_header hdr;
    uint8_t crc_area[KMRP_HEADER_SIZE];
    uint32_t got_crc;

    if (!data || !endian_out || !hdr_out) {
        kmrp_diag_set(diag, KMRP_ERR_STATE, 0u, 0u, 0u, "null header args");
        return KMRP_ERR_STATE;
    }
    if (len < KMRP_HEADER_SIZE) {
        kmrp_diag_set(diag, KMRP_ERR_RANGE, 0u, 0u, 0u,
                      "package shorter than header (%zu)", len);
        return KMRP_ERR_RANGE;
    }
    if (!magic_ok(data)) {
        kmrp_diag_set(diag, KMRP_ERR_MAGIC, 0u, 0u, 0u,
                      "bad magic %02x%02x%02x%02x",
                      data[0], data[1], data[2], data[3]);
        return KMRP_ERR_MAGIC;
    }

    e = kmrp_detect_endian(data, len);
    if (e != KMRP_ENDIAN_LE && e != KMRP_ENDIAN_BE) {
        kmrp_diag_set(diag, KMRP_ERR_FORMAT, 0u, 0u, 6u,
                      "unrecognized endian marker");
        return KMRP_ERR_FORMAT;
    }

    st = kmrp_decode_file_header(e, data, KMRP_HEADER_SIZE, &hdr);
    if (st != KMRP_OK) {
        kmrp_diag_set(diag, st, 0u, 0u, 0u, "header field decode failed");
        return st;
    }

    if (hdr.version < KMRP_VERSION_MIN_SUPPORTED ||
        hdr.version > KMRP_VERSION_MAX_SUPPORTED) {
        kmrp_diag_set(diag, KMRP_ERR_VERSION, 0u, 0u, 4u,
                      "unsupported version %u", hdr.version);
        return KMRP_ERR_VERSION;
    }

    if (!kmrp_endian_marker_valid(hdr.endian_marker)) {
        kmrp_diag_set(diag, KMRP_ERR_FORMAT, 0u, 0u, 6u,
                      "endian_marker 0x%04x invalid after decode",
                      hdr.endian_marker);
        return KMRP_ERR_FORMAT;
    }

    if (hdr.section_count == 0u || hdr.section_count > KMRP_MAX_SECTIONS) {
        kmrp_diag_set(diag, KMRP_ERR_SECTION, 0u, 0u, 16u,
                      "section_count %u out of bounds", hdr.section_count);
        return KMRP_ERR_SECTION;
    }

    if (hdr.section_off < KMRP_HEADER_SIZE ||
        (size_t)hdr.section_off > len) {
        kmrp_diag_set(diag, KMRP_ERR_RANGE, 0u, 0u, hdr.section_off,
                      "section_off %u invalid for package length %zu",
                      hdr.section_off, len);
        return KMRP_ERR_RANGE;
    }

    /* header_crc covers all header bytes with the CRC field zeroed. */
    if (hdr.header_crc != 0u) {
        memcpy(crc_area, data, KMRP_HEADER_SIZE);
        crc_area[12] = 0;
        crc_area[13] = 0;
        crc_area[14] = 0;
        crc_area[15] = 0;
        got_crc = kmrp_crc32(crc_area, KMRP_HEADER_SIZE);
        if (got_crc != hdr.header_crc) {
            kmrp_diag_set(diag, KMRP_ERR_CHECKSUM, 0u, 0u, 12u,
                          "header CRC mismatch got 0x%08x expect 0x%08x",
                          got_crc, hdr.header_crc);
            return KMRP_ERR_CHECKSUM;
        }
    }

    *endian_out = e;
    *hdr_out = hdr;
    return KMRP_OK;
}

kmrp_status kmrp_parse_footer_bytes(const uint8_t *data, size_t len,
                                    kmrp_endian endian,
                                    const kmrp_file_header *hdr,
                                    kmrp_footer *foot_out, kmrp_diag *diag)
{
    const uint8_t *fp;
    kmrp_footer foot;
    kmrp_status st;
    const kmrp_sect_ent *hint = NULL;
    size_t foot_off;

    if (!data || !hdr || !foot_out) {
        kmrp_diag_set(diag, KMRP_ERR_STATE, KMRP_TAG_FOOT, 0u, 0u,
                      "null footer args");
        return KMRP_ERR_STATE;
    }
    if (len < KMRP_HEADER_SIZE + KMRP_FOOTER_SIZE) {
        kmrp_diag_set(diag, KMRP_ERR_RANGE, KMRP_TAG_FOOT, 0u, 0u,
                      "package too small for footer");
        return KMRP_ERR_RANGE;
    }

    /*
     * Prefer the FOOT section entry when the directory is already available
     * via a prior partial parse; otherwise assume footer is the last
     * KMRP_FOOTER_SIZE bytes of the package.
     */
    foot_off = len - KMRP_FOOTER_SIZE;
    (void)hint;

    /* If section table exists, scan for FOOT entry offset. */
    if (hdr->section_off + hdr->section_count * KMRP_SECT_ENT_SIZE <= len) {
        uint32_t i;
        for (i = 0; i < hdr->section_count; i++) {
            kmrp_sect_ent ent;
            const uint8_t *row = data + hdr->section_off +
                                 (size_t)i * KMRP_SECT_ENT_SIZE;
            if (kmrp_decode_sect_ent(endian, row, KMRP_SECT_ENT_SIZE, &ent) !=
                KMRP_OK)
                continue;
            if (ent.tag == KMRP_TAG_FOOT) {
                if (ent.length >= KMRP_FOOTER_SIZE &&
                    (size_t)ent.offset + KMRP_FOOTER_SIZE <= len) {
                    foot_off = ent.offset;
                }
                break;
            }
        }
    }

    fp = data + foot_off;
    st = kmrp_decode_footer(endian, fp, KMRP_FOOTER_SIZE, &foot);
    if (st != KMRP_OK) {
        kmrp_diag_set(diag, st, KMRP_TAG_FOOT, 0u, (uint32_t)foot_off,
                      "footer decode failed");
        return st;
    }

    if (foot.tag != KMRP_TAG_FOOT) {
        kmrp_diag_set(diag, KMRP_ERR_FORMAT, KMRP_TAG_FOOT, 0u,
                      (uint32_t)foot_off, "footer tag 0x%08x != FOOT",
                      foot.tag);
        return KMRP_ERR_FORMAT;
    }

    if (foot.package_id != 0u && hdr->package_id != 0u &&
        foot.package_id != hdr->package_id) {
        kmrp_diag_set(diag, KMRP_ERR_VALIDATE, KMRP_TAG_FOOT, 0u,
                      (uint32_t)foot_off,
                      "footer package_id mismatch header");
        return KMRP_ERR_VALIDATE;
    }

    if (foot.total_bytes != 0u && (size_t)foot.total_bytes != len) {
        kmrp_diag_set(diag, KMRP_ERR_VALIDATE, KMRP_TAG_FOOT, 0u,
                      (uint32_t)foot_off,
                      "footer total_bytes %u != package %zu",
                      foot.total_bytes, len);
        return KMRP_ERR_VALIDATE;
    }

    *foot_out = foot;
    return KMRP_OK;
}

kmrp_status kmrp_verify_package_crc(const uint8_t *data, size_t len,
                                    const kmrp_file_header *hdr,
                                    const kmrp_footer *foot, int strict,
                                    kmrp_diag *diag)
{
    uint32_t table_crc;
    uint32_t body_crc;
    size_t body_len;

    if (!data || !hdr || !foot)
        return KMRP_ERR_STATE;

    if (!strict && foot->body_crc == 0u && foot->section_crc == 0u)
        return KMRP_OK;

    table_crc = 0u;
    if (hdr->section_count > 0u) {
        uint32_t tb;
        uint32_t end;
        if (kmrp_overflow_mul_u32(hdr->section_count, KMRP_SECT_ENT_SIZE, &tb) ||
            kmrp_overflow_add_u32(hdr->section_off, tb, &end) ||
            (size_t)end > len) {
            kmrp_diag_set(diag, KMRP_ERR_RANGE, 0u, 0u, hdr->section_off,
                          "cannot CRC section table");
            return KMRP_ERR_RANGE;
        }
        table_crc = kmrp_crc32(data + hdr->section_off, tb);
    }

    if (foot->section_crc != 0u && table_crc != foot->section_crc) {
        kmrp_diag_set(diag, KMRP_ERR_CHECKSUM, KMRP_TAG_FOOT, 0u, 0u,
                      "section table CRC mismatch got 0x%08x expect 0x%08x",
                      table_crc, foot->section_crc);
        return KMRP_ERR_CHECKSUM;
    }

    /*
     * Body CRC covers bytes after the header through the start of the footer
     * region (exclusive). When FOOT is at the end, that is len - footer.
     */
    if (len < KMRP_HEADER_SIZE + KMRP_FOOTER_SIZE)
        return KMRP_ERR_RANGE;
    body_len = len - KMRP_HEADER_SIZE - KMRP_FOOTER_SIZE;
    body_crc = kmrp_crc32(data + KMRP_HEADER_SIZE, body_len);

    if (foot->body_crc != 0u && body_crc != foot->body_crc) {
        if (strict) {
            kmrp_diag_set(diag, KMRP_ERR_CHECKSUM, KMRP_TAG_FOOT, 0u, 0u,
                          "body CRC mismatch got 0x%08x expect 0x%08x",
                          body_crc, foot->body_crc);
            return KMRP_ERR_CHECKSUM;
        }
        /* Non-strict: treat as soft warning via diag message only. */
        kmrp_diag_set(diag, KMRP_OK, KMRP_TAG_FOOT, 0u, 0u,
                      "body CRC mismatch ignored (strict_crc=0)");
    }

    return KMRP_OK;
}

static kmrp_status frame_from_buffer(const uint8_t *data, size_t len,
                                     int strict_crc, int allow_legacy,
                                     kmrp_package_frame *frame,
                                     kmrp_diag *diag)
{
    kmrp_status st;

    if (!frame)
        return KMRP_ERR_STATE;
    memset(frame, 0, sizeof(*frame));

    st = kmrp_parse_header_bytes(data, len, &frame->endian, &frame->header,
                                 diag);
    if (st != KMRP_OK)
        return st;

    if (frame->header.version == KMRP_VERSION_LEGACY && !allow_legacy) {
        kmrp_diag_set(diag, KMRP_ERR_LEGACY, 0u, 0u, 4u,
                      "legacy version 1 rejected (allow_legacy=0)");
        return KMRP_ERR_LEGACY;
    }

    frame->header_ok = 1;

    st = kmrp_parse_footer_bytes(data, len, frame->endian, &frame->header,
                                 &frame->footer, diag);
    if (st != KMRP_OK)
        return st;
    frame->has_footer = 1;
    frame->footer_ok = 1;

    st = kmrp_verify_package_crc(data, len, &frame->header, &frame->footer,
                                 strict_crc, diag);
    if (st != KMRP_OK)
        return st;
    frame->crc_ok = 1;
    return KMRP_OK;
}

kmrp_status kmrp_package_load_into_session(kmrp_session *s,
                                           const uint8_t *data, size_t len,
                                           int copy, kmrp_package_frame *frame)
{
    kmrp_status st;
    kmrp_package_frame local;

    if (!s || !data)
        return KMRP_ERR_STATE;
    if (!frame)
        frame = &local;

    if (copy) {
        st = kmrp_owned_buf_assign_copy(&s->package, data, len);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, 0u, 0u, 0u,
                          "failed to copy package into session");
            return st;
        }
    } else {
        kmrp_owned_buf_clear(&s->package);
        s->package.data = (uint8_t *)data; /* caller retains ownership */
        s->package.len = len;
        s->package.cap = len;
        s->package.owned = 0;
    }

    st = frame_from_buffer(s->package.data, s->package.len, s->opts.strict_crc,
                           s->opts.allow_legacy, frame, &s->diag);
    if (st != KMRP_OK)
        return st;

    if (frame->header.version == KMRP_VERSION_LEGACY)
        s->legacy = 1;

    s->stats.bytes_read += (uint64_t)len;
    return KMRP_OK;
}

kmrp_status kmrp_package_read_memory(kmrp_session *s, const uint8_t *data,
                                     size_t len, kmrp_package_frame *frame)
{
    return kmrp_package_load_into_session(s, data, len, 1, frame);
}

kmrp_status kmrp_package_read_file(kmrp_session *s, const char *path,
                                   kmrp_package_frame *frame)
{
    kmrp_status st;
    kmrp_package_frame local;

    if (!s || !path)
        return KMRP_ERR_STATE;
    if (!frame)
        frame = &local;

    st = kmrp_owned_buf_load_file(&s->package, path, &s->diag);
    if (st != KMRP_OK)
        return st;

    st = frame_from_buffer(s->package.data, s->package.len, s->opts.strict_crc,
                           s->opts.allow_legacy, frame, &s->diag);
    if (st != KMRP_OK)
        return st;

    if (frame->header.version == KMRP_VERSION_LEGACY)
        s->legacy = 1;

    s->stats.bytes_read += (uint64_t)s->package.len;
    return KMRP_OK;
}
