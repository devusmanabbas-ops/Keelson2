/* Convert KMRP on-wire records to host-endian structs. */
#ifndef KEELSON_INTERNAL_ENDIAN_CODEC_H
#define KEELSON_INTERNAL_ENDIAN_CODEC_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Packed on-wire sizes (sequential table records). */
#define KMRP_WIRE_WORKLOG     48u
#define KMRP_WIRE_FAULT       32u
#define KMRP_WIRE_PART        36u
#define KMRP_WIRE_XREF        24u
#define KMRP_WIRE_AIRCRAFT    36u
#define KMRP_WIRE_META        36u
#define KMRP_WIRE_EXT         28u
#define KMRP_WIRE_INDEX       20u
#define KMRP_WIRE_SENSOR_HDR  32u

kmrp_endian kmrp_endian_from_marker(uint16_t marker);
int         kmrp_endian_marker_valid(uint16_t marker);

void kmrp_decode_u16(kmrp_endian e, const uint8_t *p, uint16_t *out);
void kmrp_decode_u32(kmrp_endian e, const uint8_t *p, uint32_t *out);
void kmrp_decode_u64(kmrp_endian e, const uint8_t *p, uint64_t *out);

void kmrp_encode_u16(kmrp_endian e, uint8_t *p, uint16_t v);
void kmrp_encode_u32(kmrp_endian e, uint8_t *p, uint32_t v);
void kmrp_encode_u64(kmrp_endian e, uint8_t *p, uint64_t v);

kmrp_status kmrp_decode_file_header(kmrp_endian e, const uint8_t *src,
                                    size_t len, kmrp_file_header *out);
kmrp_status kmrp_decode_sect_ent(kmrp_endian e, const uint8_t *src,
                                 size_t len, kmrp_sect_ent *out);
kmrp_status kmrp_decode_footer(kmrp_endian e, const uint8_t *src,
                               size_t len, kmrp_footer *out);

kmrp_status kmrp_decode_aircraft(kmrp_endian e, const uint8_t *src,
                                 size_t len, kmrp_aircraft *out);
kmrp_status kmrp_decode_worklog(kmrp_endian e, const uint8_t *src,
                                size_t len, kmrp_worklog *out);
kmrp_status kmrp_decode_fault(kmrp_endian e, const uint8_t *src,
                              size_t len, kmrp_fault *out);
kmrp_status kmrp_decode_part(kmrp_endian e, const uint8_t *src,
                             size_t len, kmrp_part *out);
kmrp_status kmrp_decode_xref(kmrp_endian e, const uint8_t *src,
                             size_t len, kmrp_xref *out);
kmrp_status kmrp_decode_sensor_hdr(kmrp_endian e, const uint8_t *src,
                                   size_t len, kmrp_sensor_hdr *out);
kmrp_status kmrp_decode_meta(kmrp_endian e, const uint8_t *src,
                             size_t len, kmrp_meta *out);
kmrp_status kmrp_decode_index_ent(kmrp_endian e, const uint8_t *src,
                                  size_t len, kmrp_index_ent *out);
kmrp_status kmrp_decode_ext_rec(kmrp_endian e, const uint8_t *src,
                                size_t len, kmrp_ext_rec *out);

/* Encode helpers for export / round-trip paths. */
kmrp_status kmrp_encode_file_header(kmrp_endian e, const kmrp_file_header *in,
                                    uint8_t *dst, size_t len);
kmrp_status kmrp_encode_sect_ent(kmrp_endian e, const kmrp_sect_ent *in,
                                 uint8_t *dst, size_t len);
kmrp_status kmrp_encode_footer(kmrp_endian e, const kmrp_footer *in,
                               uint8_t *dst, size_t len);
kmrp_status kmrp_encode_worklog(kmrp_endian e, const kmrp_worklog *in,
                                uint8_t *dst, size_t len);
kmrp_status kmrp_encode_fault(kmrp_endian e, const kmrp_fault *in,
                              uint8_t *dst, size_t len);
kmrp_status kmrp_encode_part(kmrp_endian e, const kmrp_part *in,
                             uint8_t *dst, size_t len);
kmrp_status kmrp_encode_xref(kmrp_endian e, const kmrp_xref *in,
                             uint8_t *dst, size_t len);
kmrp_status kmrp_encode_aircraft(kmrp_endian e, const kmrp_aircraft *in,
                                 uint8_t *dst, size_t len);
kmrp_status kmrp_encode_meta(kmrp_endian e, const kmrp_meta *in,
                             uint8_t *dst, size_t len);
kmrp_status kmrp_encode_ext_rec(kmrp_endian e, const kmrp_ext_rec *in,
                                uint8_t *dst, size_t len);
kmrp_status kmrp_encode_index_ent(kmrp_endian e, const kmrp_index_ent *in,
                                  uint8_t *dst, size_t len);
kmrp_status kmrp_encode_sensor_hdr(kmrp_endian e, const kmrp_sensor_hdr *in,
                                   uint8_t *dst, size_t len);

uint32_t kmrp_wire_rec_size(kmrp_rec_kind kind);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_ENDIAN_CODEC_H */
