#include "endian_codec.h"

#include "util.h"

#include <string.h>

kmrp_endian kmrp_endian_from_marker(uint16_t marker)
{
    if (marker == 0xFFFEu)
        return KMRP_ENDIAN_LE;
    if (marker == 0xFEFFu)
        return KMRP_ENDIAN_BE;
    return (kmrp_endian)0;
}

int kmrp_endian_marker_valid(uint16_t marker)
{
    return marker == 0xFFFEu || marker == 0xFEFFu;
}

void kmrp_decode_u16(kmrp_endian e, const uint8_t *p, uint16_t *out)
{
    if (!p || !out)
        return;
    *out = (e == KMRP_ENDIAN_BE) ? kmrp_read_u16_be(p) : kmrp_read_u16_le(p);
}

void kmrp_decode_u32(kmrp_endian e, const uint8_t *p, uint32_t *out)
{
    if (!p || !out)
        return;
    *out = (e == KMRP_ENDIAN_BE) ? kmrp_read_u32_be(p) : kmrp_read_u32_le(p);
}

void kmrp_decode_u64(kmrp_endian e, const uint8_t *p, uint64_t *out)
{
    if (!p || !out)
        return;
    *out = (e == KMRP_ENDIAN_BE) ? kmrp_read_u64_be(p) : kmrp_read_u64_le(p);
}

void kmrp_encode_u16(kmrp_endian e, uint8_t *p, uint16_t v)
{
    if (!p)
        return;
    if (e == KMRP_ENDIAN_BE) {
        p[0] = (uint8_t)((v >> 8) & 0xffu);
        p[1] = (uint8_t)(v & 0xffu);
    } else {
        kmrp_write_u16_le(p, v);
    }
}

void kmrp_encode_u32(kmrp_endian e, uint8_t *p, uint32_t v)
{
    if (!p)
        return;
    if (e == KMRP_ENDIAN_BE) {
        p[0] = (uint8_t)((v >> 24) & 0xffu);
        p[1] = (uint8_t)((v >> 16) & 0xffu);
        p[2] = (uint8_t)((v >> 8) & 0xffu);
        p[3] = (uint8_t)(v & 0xffu);
    } else {
        kmrp_write_u32_le(p, v);
    }
}

void kmrp_encode_u64(kmrp_endian e, uint8_t *p, uint64_t v)
{
    if (!p)
        return;
    if (e == KMRP_ENDIAN_BE) {
        kmrp_encode_u32(e, p, (uint32_t)((v >> 32) & 0xffffffffu));
        kmrp_encode_u32(e, p + 4, (uint32_t)(v & 0xffffffffu));
    } else {
        kmrp_write_u64_le(p, v);
    }
}

uint32_t kmrp_wire_rec_size(kmrp_rec_kind kind)
{
    switch (kind) {
    case KMRP_REC_WORKLOG:  return KMRP_WIRE_WORKLOG;
    case KMRP_REC_FAULT:    return KMRP_WIRE_FAULT;
    case KMRP_REC_PART:     return KMRP_WIRE_PART;
    case KMRP_REC_XREF:     return KMRP_WIRE_XREF;
    case KMRP_REC_AIRCRAFT: return KMRP_WIRE_AIRCRAFT;
    case KMRP_REC_META:     return KMRP_WIRE_META;
    case KMRP_REC_EXT:      return KMRP_WIRE_EXT;
    case KMRP_REC_INDEX:    return KMRP_WIRE_INDEX;
    case KMRP_REC_SENSOR:   return KMRP_WIRE_SENSOR_HDR;
    default:                return 0u;
    }
}

kmrp_status kmrp_decode_file_header(kmrp_endian e, const uint8_t *src,
                                    size_t len, kmrp_file_header *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_HEADER_SIZE)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    memcpy(out->magic, src, 4u);
    kmrp_decode_u16(e, src + 4, &out->version);
    kmrp_decode_u16(e, src + 6, &out->endian_marker);
    kmrp_decode_u32(e, src + 8, &out->flags);
    kmrp_decode_u32(e, src + 12, &out->header_crc);
    kmrp_decode_u32(e, src + 16, &out->section_count);
    kmrp_decode_u32(e, src + 20, &out->section_off);
    kmrp_decode_u64(e, src + 24, &out->package_id);
    kmrp_decode_u32(e, src + 32, &out->created_utc);
    kmrp_decode_u32(e, src + 36, &out->reserved0);
    kmrp_decode_u32(e, src + 40, &out->reserved1);
    return KMRP_OK;
}

kmrp_status kmrp_decode_sect_ent(kmrp_endian e, const uint8_t *src,
                                 size_t len, kmrp_sect_ent *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_SECT_ENT_SIZE)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->tag);
    kmrp_decode_u32(e, src + 4, &out->flags);
    kmrp_decode_u32(e, src + 8, &out->offset);
    kmrp_decode_u32(e, src + 12, &out->length);
    kmrp_decode_u32(e, src + 16, &out->record_count);
    kmrp_decode_u32(e, src + 20, &out->crc32);
    return KMRP_OK;
}

kmrp_status kmrp_decode_footer(kmrp_endian e, const uint8_t *src,
                               size_t len, kmrp_footer *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_FOOTER_SIZE)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->tag);
    kmrp_decode_u32(e, src + 4, &out->flags);
    kmrp_decode_u32(e, src + 8, &out->body_crc);
    kmrp_decode_u32(e, src + 12, &out->section_crc);
    kmrp_decode_u64(e, src + 16, &out->package_id);
    kmrp_decode_u32(e, src + 24, &out->total_bytes);
    kmrp_decode_u32(e, src + 28, &out->reserved);
    return KMRP_OK;
}

kmrp_status kmrp_decode_aircraft(kmrp_endian e, const uint8_t *src,
                                 size_t len, kmrp_aircraft *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_AIRCRAFT)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->tail_str);
    kmrp_decode_u32(e, src + 4, &out->type_str);
    kmrp_decode_u32(e, src + 8, &out->serial_str);
    kmrp_decode_u32(e, src + 12, &out->operator_str);
    kmrp_decode_u16(e, src + 16, &out->ata_chapter);
    kmrp_decode_u16(e, src + 18, &out->fleet_code);
    kmrp_decode_u32(e, src + 20, &out->hours_airframe);
    kmrp_decode_u32(e, src + 24, &out->cycles);
    kmrp_decode_u32(e, src + 28, &out->last_mx_utc);
    kmrp_decode_u32(e, src + 32, &out->flags);
    return KMRP_OK;
}

kmrp_status kmrp_decode_worklog(kmrp_endian e, const uint8_t *src,
                                size_t len, kmrp_worklog *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_WORKLOG)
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
    kmrp_decode_u32(e, src + 40, &out->ext_payload_off);
    kmrp_decode_u32(e, src + 44, &out->ext_payload_len);
    return KMRP_OK;
}

kmrp_status kmrp_decode_fault(kmrp_endian e, const uint8_t *src,
                              size_t len, kmrp_fault *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_FAULT)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->id);
    kmrp_decode_u32(e, src + 4, &out->code_str);
    kmrp_decode_u32(e, src + 8, &out->message_str);
    kmrp_decode_u32(e, src + 12, &out->system_str);
    kmrp_decode_u32(e, src + 16, &out->raised_utc);
    kmrp_decode_u16(e, src + 20, &out->class_code);
    kmrp_decode_u16(e, src + 22, &out->phase);
    kmrp_decode_u32(e, src + 24, &out->correlated_work);
    kmrp_decode_u32(e, src + 28, &out->flags);
    return KMRP_OK;
}

kmrp_status kmrp_decode_part(kmrp_endian e, const uint8_t *src,
                             size_t len, kmrp_part *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_PART)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->id);
    kmrp_decode_u32(e, src + 4, &out->part_no_str);
    kmrp_decode_u32(e, src + 8, &out->serial_str);
    kmrp_decode_u32(e, src + 12, &out->lot_str);
    kmrp_decode_u32(e, src + 16, &out->vendor_str);
    kmrp_decode_u32(e, src + 20, &out->qty_x100);
    kmrp_decode_u16(e, src + 24, &out->unit);
    kmrp_decode_u16(e, src + 26, &out->condition);
    kmrp_decode_u32(e, src + 28, &out->installed_utc);
    kmrp_decode_u32(e, src + 32, &out->flags);
    return KMRP_OK;
}

kmrp_status kmrp_decode_xref(kmrp_endian e, const uint8_t *src,
                             size_t len, kmrp_xref *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_XREF)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->id);
    kmrp_decode_u16(e, src + 4, &out->kind);
    kmrp_decode_u16(e, src + 6, &out->flags);
    kmrp_decode_u32(e, src + 8, &out->left_id);
    kmrp_decode_u32(e, src + 12, &out->right_id);
    kmrp_decode_u32(e, src + 16, &out->note_str);
    kmrp_decode_u32(e, src + 20, &out->strength);
    return KMRP_OK;
}

kmrp_status kmrp_decode_sensor_hdr(kmrp_endian e, const uint8_t *src,
                                   size_t len, kmrp_sensor_hdr *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_SENSOR_HDR)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->id);
    kmrp_decode_u32(e, src + 4, &out->channel_str);
    kmrp_decode_u32(e, src + 8, &out->unit_str);
    kmrp_decode_u32(e, src + 12, &out->sample_count);
    kmrp_decode_u32(e, src + 16, &out->sample_bytes);
    kmrp_decode_u32(e, src + 20, &out->captured_utc);
    kmrp_decode_u16(e, src + 24, &out->sample_format);
    kmrp_decode_u16(e, src + 26, &out->flags);
    kmrp_decode_u32(e, src + 28, &out->work_link);
    return KMRP_OK;
}

kmrp_status kmrp_decode_meta(kmrp_endian e, const uint8_t *src,
                             size_t len, kmrp_meta *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_META)
        return KMRP_ERR_RANGE;

    /*
     * Wire layout matches common host sizeof(kmrp_meta)=36:
     * six u32 fields, four reserved/pad bytes, then u64 source_package.
     */
    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->facility_str);
    kmrp_decode_u32(e, src + 4, &out->tool_str);
    kmrp_decode_u32(e, src + 8, &out->inspector_str);
    kmrp_decode_u32(e, src + 12, &out->notes_str);
    kmrp_decode_u32(e, src + 16, &out->schema_rev);
    kmrp_decode_u32(e, src + 20, &out->flags);
    kmrp_decode_u64(e, src + 28, &out->source_package);
    return KMRP_OK;
}

kmrp_status kmrp_decode_index_ent(kmrp_endian e, const uint8_t *src,
                                  size_t len, kmrp_index_ent *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_INDEX)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->kind);
    kmrp_decode_u32(e, src + 4, &out->id);
    kmrp_decode_u32(e, src + 8, &out->section_tag);
    kmrp_decode_u32(e, src + 12, &out->record_off);
    kmrp_decode_u32(e, src + 16, &out->aux);
    return KMRP_OK;
}

kmrp_status kmrp_decode_ext_rec(kmrp_endian e, const uint8_t *src,
                                size_t len, kmrp_ext_rec *out)
{
    if (!src || !out)
        return KMRP_ERR_STATE;
    if (len < KMRP_WIRE_EXT)
        return KMRP_ERR_RANGE;

    memset(out, 0, sizeof(*out));
    kmrp_decode_u32(e, src + 0, &out->id);
    kmrp_decode_u32(e, src + 4, &out->type_str);
    kmrp_decode_u32(e, src + 8, &out->payload_off);
    kmrp_decode_u32(e, src + 12, &out->payload_len);
    kmrp_decode_u32(e, src + 16, &out->parent_kind);
    kmrp_decode_u32(e, src + 20, &out->parent_id);
    kmrp_decode_u32(e, src + 24, &out->flags);
    return KMRP_OK;
}

kmrp_status kmrp_encode_file_header(kmrp_endian e, const kmrp_file_header *in,
                                    uint8_t *dst, size_t len)
{
    if (!in || !dst)
        return KMRP_ERR_STATE;
    if (len < KMRP_HEADER_SIZE)
        return KMRP_ERR_RANGE;

    memset(dst, 0, KMRP_HEADER_SIZE);
    memcpy(dst, in->magic, 4u);
    kmrp_encode_u16(e, dst + 4, in->version);
    kmrp_encode_u16(e, dst + 6, in->endian_marker);
    kmrp_encode_u32(e, dst + 8, in->flags);
    kmrp_encode_u32(e, dst + 12, in->header_crc);
    kmrp_encode_u32(e, dst + 16, in->section_count);
    kmrp_encode_u32(e, dst + 20, in->section_off);
    kmrp_encode_u64(e, dst + 24, in->package_id);
    kmrp_encode_u32(e, dst + 32, in->created_utc);
    kmrp_encode_u32(e, dst + 36, in->reserved0);
    kmrp_encode_u32(e, dst + 40, in->reserved1);
    return KMRP_OK;
}

kmrp_status kmrp_encode_sect_ent(kmrp_endian e, const kmrp_sect_ent *in,
                                 uint8_t *dst, size_t len)
{
    if (!in || !dst)
        return KMRP_ERR_STATE;
    if (len < KMRP_SECT_ENT_SIZE)
        return KMRP_ERR_RANGE;

    kmrp_encode_u32(e, dst + 0, in->tag);
    kmrp_encode_u32(e, dst + 4, in->flags);
    kmrp_encode_u32(e, dst + 8, in->offset);
    kmrp_encode_u32(e, dst + 12, in->length);
    kmrp_encode_u32(e, dst + 16, in->record_count);
    kmrp_encode_u32(e, dst + 20, in->crc32);
    return KMRP_OK;
}

kmrp_status kmrp_encode_footer(kmrp_endian e, const kmrp_footer *in,
                               uint8_t *dst, size_t len)
{
    if (!in || !dst)
        return KMRP_ERR_STATE;
    if (len < KMRP_FOOTER_SIZE)
        return KMRP_ERR_RANGE;

    kmrp_encode_u32(e, dst + 0, in->tag);
    kmrp_encode_u32(e, dst + 4, in->flags);
    kmrp_encode_u32(e, dst + 8, in->body_crc);
    kmrp_encode_u32(e, dst + 12, in->section_crc);
    kmrp_encode_u64(e, dst + 16, in->package_id);
    kmrp_encode_u32(e, dst + 24, in->total_bytes);
    kmrp_encode_u32(e, dst + 28, in->reserved);
    return KMRP_OK;
}

kmrp_status kmrp_encode_worklog(kmrp_endian e, const kmrp_worklog *in,
                                uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_WORKLOG)
        return KMRP_ERR_RANGE;
    kmrp_encode_u32(e, dst + 0, in->id);
    kmrp_encode_u32(e, dst + 4, in->station_str);
    kmrp_encode_u32(e, dst + 8, in->tech_str);
    kmrp_encode_u32(e, dst + 12, in->description_str);
    kmrp_encode_u32(e, dst + 16, in->ata_ref);
    kmrp_encode_u32(e, dst + 20, in->opened_utc);
    kmrp_encode_u32(e, dst + 24, in->closed_utc);
    kmrp_encode_u16(e, dst + 28, in->status);
    kmrp_encode_u16(e, dst + 30, in->severity);
    kmrp_encode_u32(e, dst + 32, in->hours_spent_x100);
    kmrp_encode_u32(e, dst + 36, in->flags);
    kmrp_encode_u32(e, dst + 40, in->ext_payload_off);
    kmrp_encode_u32(e, dst + 44, in->ext_payload_len);
    return KMRP_OK;
}

kmrp_status kmrp_encode_fault(kmrp_endian e, const kmrp_fault *in,
                              uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_FAULT)
        return KMRP_ERR_RANGE;
    kmrp_encode_u32(e, dst + 0, in->id);
    kmrp_encode_u32(e, dst + 4, in->code_str);
    kmrp_encode_u32(e, dst + 8, in->message_str);
    kmrp_encode_u32(e, dst + 12, in->system_str);
    kmrp_encode_u32(e, dst + 16, in->raised_utc);
    kmrp_encode_u16(e, dst + 20, in->class_code);
    kmrp_encode_u16(e, dst + 22, in->phase);
    kmrp_encode_u32(e, dst + 24, in->correlated_work);
    kmrp_encode_u32(e, dst + 28, in->flags);
    return KMRP_OK;
}

kmrp_status kmrp_encode_part(kmrp_endian e, const kmrp_part *in,
                             uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_PART)
        return KMRP_ERR_RANGE;
    kmrp_encode_u32(e, dst + 0, in->id);
    kmrp_encode_u32(e, dst + 4, in->part_no_str);
    kmrp_encode_u32(e, dst + 8, in->serial_str);
    kmrp_encode_u32(e, dst + 12, in->lot_str);
    kmrp_encode_u32(e, dst + 16, in->vendor_str);
    kmrp_encode_u32(e, dst + 20, in->qty_x100);
    kmrp_encode_u16(e, dst + 24, in->unit);
    kmrp_encode_u16(e, dst + 26, in->condition);
    kmrp_encode_u32(e, dst + 28, in->installed_utc);
    kmrp_encode_u32(e, dst + 32, in->flags);
    return KMRP_OK;
}

kmrp_status kmrp_encode_xref(kmrp_endian e, const kmrp_xref *in,
                             uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_XREF)
        return KMRP_ERR_RANGE;
    kmrp_encode_u32(e, dst + 0, in->id);
    kmrp_encode_u16(e, dst + 4, in->kind);
    kmrp_encode_u16(e, dst + 6, in->flags);
    kmrp_encode_u32(e, dst + 8, in->left_id);
    kmrp_encode_u32(e, dst + 12, in->right_id);
    kmrp_encode_u32(e, dst + 16, in->note_str);
    kmrp_encode_u32(e, dst + 20, in->strength);
    return KMRP_OK;
}

kmrp_status kmrp_encode_aircraft(kmrp_endian e, const kmrp_aircraft *in,
                                 uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_AIRCRAFT)
        return KMRP_ERR_RANGE;
    kmrp_encode_u32(e, dst + 0, in->tail_str);
    kmrp_encode_u32(e, dst + 4, in->type_str);
    kmrp_encode_u32(e, dst + 8, in->serial_str);
    kmrp_encode_u32(e, dst + 12, in->operator_str);
    kmrp_encode_u16(e, dst + 16, in->ata_chapter);
    kmrp_encode_u16(e, dst + 18, in->fleet_code);
    kmrp_encode_u32(e, dst + 20, in->hours_airframe);
    kmrp_encode_u32(e, dst + 24, in->cycles);
    kmrp_encode_u32(e, dst + 28, in->last_mx_utc);
    kmrp_encode_u32(e, dst + 32, in->flags);
    return KMRP_OK;
}

kmrp_status kmrp_encode_meta(kmrp_endian e, const kmrp_meta *in,
                             uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_META)
        return KMRP_ERR_RANGE;
    memset(dst, 0, KMRP_WIRE_META);
    kmrp_encode_u32(e, dst + 0, in->facility_str);
    kmrp_encode_u32(e, dst + 4, in->tool_str);
    kmrp_encode_u32(e, dst + 8, in->inspector_str);
    kmrp_encode_u32(e, dst + 12, in->notes_str);
    kmrp_encode_u32(e, dst + 16, in->schema_rev);
    kmrp_encode_u32(e, dst + 20, in->flags);
    kmrp_encode_u64(e, dst + 28, in->source_package);
    return KMRP_OK;
}

kmrp_status kmrp_encode_ext_rec(kmrp_endian e, const kmrp_ext_rec *in,
                                uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_EXT)
        return KMRP_ERR_RANGE;
    kmrp_encode_u32(e, dst + 0, in->id);
    kmrp_encode_u32(e, dst + 4, in->type_str);
    kmrp_encode_u32(e, dst + 8, in->payload_off);
    kmrp_encode_u32(e, dst + 12, in->payload_len);
    kmrp_encode_u32(e, dst + 16, in->parent_kind);
    kmrp_encode_u32(e, dst + 20, in->parent_id);
    kmrp_encode_u32(e, dst + 24, in->flags);
    return KMRP_OK;
}

kmrp_status kmrp_encode_index_ent(kmrp_endian e, const kmrp_index_ent *in,
                                  uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_INDEX)
        return KMRP_ERR_RANGE;
    kmrp_encode_u32(e, dst + 0, in->kind);
    kmrp_encode_u32(e, dst + 4, in->id);
    kmrp_encode_u32(e, dst + 8, in->section_tag);
    kmrp_encode_u32(e, dst + 12, in->record_off);
    kmrp_encode_u32(e, dst + 16, in->aux);
    return KMRP_OK;
}

kmrp_status kmrp_encode_sensor_hdr(kmrp_endian e, const kmrp_sensor_hdr *in,
                                   uint8_t *dst, size_t len)
{
    if (!in || !dst || len < KMRP_WIRE_SENSOR_HDR)
        return KMRP_ERR_RANGE;
    kmrp_encode_u32(e, dst + 0, in->id);
    kmrp_encode_u32(e, dst + 4, in->channel_str);
    kmrp_encode_u32(e, dst + 8, in->unit_str);
    kmrp_encode_u32(e, dst + 12, in->sample_count);
    kmrp_encode_u32(e, dst + 16, in->sample_bytes);
    kmrp_encode_u32(e, dst + 20, in->captured_utc);
    kmrp_encode_u16(e, dst + 24, in->sample_format);
    kmrp_encode_u16(e, dst + 26, in->flags);
    kmrp_encode_u32(e, dst + 28, in->work_link);
    return KMRP_OK;
}
