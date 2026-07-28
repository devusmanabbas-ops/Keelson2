/* Load KMRP packages from memory or file and parse framing. */
#ifndef KEELSON_INTERNAL_PACKAGE_READER_H
#define KEELSON_INTERNAL_PACKAGE_READER_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"
#include "session.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kmrp_package_frame {
    kmrp_file_header header;
    kmrp_footer      footer;
    kmrp_endian      endian;
    int              has_footer;
    int              header_ok;
    int              footer_ok;
    int              crc_ok;
} kmrp_package_frame;

void kmrp_owned_buf_init(kmrp_owned_buf *b);
void kmrp_owned_buf_clear(kmrp_owned_buf *b);
kmrp_status kmrp_owned_buf_assign_copy(kmrp_owned_buf *b, const uint8_t *data,
                                       size_t len);
kmrp_status kmrp_owned_buf_adopt(kmrp_owned_buf *b, uint8_t *data, size_t len,
                                 size_t cap);
kmrp_status kmrp_owned_buf_load_file(kmrp_owned_buf *b, const char *path,
                                     kmrp_diag *diag);

kmrp_endian kmrp_detect_endian(const uint8_t *data, size_t len);

kmrp_status kmrp_parse_header_bytes(const uint8_t *data, size_t len,
                                    kmrp_endian *endian_out,
                                    kmrp_file_header *hdr_out,
                                    kmrp_diag *diag);

kmrp_status kmrp_parse_footer_bytes(const uint8_t *data, size_t len,
                                    kmrp_endian endian,
                                    const kmrp_file_header *hdr,
                                    kmrp_footer *foot_out, kmrp_diag *diag);

kmrp_status kmrp_verify_package_crc(const uint8_t *data, size_t len,
                                    const kmrp_file_header *hdr,
                                    const kmrp_footer *foot, int strict,
                                    kmrp_diag *diag);

kmrp_status kmrp_package_read_memory(kmrp_session *s, const uint8_t *data,
                                     size_t len, kmrp_package_frame *frame);
kmrp_status kmrp_package_read_file(kmrp_session *s, const char *path,
                                   kmrp_package_frame *frame);

/* Populate session package buffer and frame; does not decode sections. */
kmrp_status kmrp_package_load_into_session(kmrp_session *s,
                                           const uint8_t *data, size_t len,
                                           int copy, kmrp_package_frame *frame);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_PACKAGE_READER_H */
