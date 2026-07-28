/* Incremental section decoder with reusable scratch buffer. */
#ifndef KEELSON_INTERNAL_DECODER_H
#define KEELSON_INTERNAL_DECODER_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"
#include "session.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum kmrp_decoder_state {
    KMRP_DEC_IDLE = 0,
    KMRP_DEC_HEADER = 1,
    KMRP_DEC_RECORDS = 2,
    KMRP_DEC_DONE = 3,
    KMRP_DEC_ERROR = 4
} kmrp_decoder_state;

typedef struct kmrp_decoder {
    kmrp_decoder_state state;
    kmrp_endian        endian;
    uint32_t           section_tag;
    uint32_t           expected_count;
    uint32_t           decoded_count;
    uint32_t           cursor;      /* byte offset into current blob */
    uint32_t           blob_len;

    uint8_t           *scratch;
    size_t             scratch_cap;
    size_t             scratch_used;

    kmrp_status        last_error;
} kmrp_decoder;

kmrp_decoder *kmrp_decoder_create(size_t scratch_cap);
void          kmrp_decoder_destroy(kmrp_decoder *d);

/* Reset decode progress and scratch used; keep capacity/allocation. */
void          kmrp_decoder_reset(kmrp_decoder *d);
void          kmrp_decoder_set_endian(kmrp_decoder *d, kmrp_endian e);

kmrp_status   kmrp_decoder_ensure_scratch(kmrp_decoder *d, size_t need);

kmrp_status   kmrp_decoder_begin(kmrp_decoder *d, uint32_t tag,
                                 uint32_t record_count, size_t blob_len);
kmrp_status   kmrp_decoder_finish(kmrp_decoder *d, kmrp_diag *diag);

/* Decode an entire section blob into session slab storage. */
kmrp_status   kmrp_decoder_decode_section(kmrp_decoder *d, kmrp_session *s,
                                          uint32_t tag, const uint8_t *blob,
                                          size_t len, uint32_t record_count);

kmrp_status   kmrp_decoder_wlog(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len,
                                uint32_t record_count);
kmrp_status   kmrp_decoder_fcod(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len,
                                uint32_t record_count);
kmrp_status   kmrp_decoder_part(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len,
                                uint32_t record_count);
kmrp_status   kmrp_decoder_xrif(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len,
                                uint32_t record_count);
kmrp_status   kmrp_decoder_sens(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len,
                                uint32_t record_count);
kmrp_status   kmrp_decoder_acft(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len);
kmrp_status   kmrp_decoder_meta(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len);
kmrp_status   kmrp_decoder_extn(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len,
                                uint32_t record_count);
kmrp_status   kmrp_decoder_idx1(kmrp_decoder *d, kmrp_session *s,
                                const uint8_t *blob, size_t len,
                                uint32_t record_count);

kmrp_decoder_state kmrp_decoder_get_state(const kmrp_decoder *d);
uint32_t           kmrp_decoder_decoded(const kmrp_decoder *d);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_DECODER_H */
