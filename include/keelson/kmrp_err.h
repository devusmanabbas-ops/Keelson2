/* Keelson KMRP — status codes and diagnostic helpers. */
#ifndef KEELSON_KMRP_ERR_H
#define KEELSON_KMRP_ERR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum kmrp_status {
    KMRP_OK = 0,
    KMRP_ERR_IO = 1,
    KMRP_ERR_NOMEM = 2,
    KMRP_ERR_RANGE = 3,
    KMRP_ERR_FORMAT = 4,
    KMRP_ERR_MAGIC = 5,
    KMRP_ERR_VERSION = 6,
    KMRP_ERR_CHECKSUM = 7,
    KMRP_ERR_SECTION = 8,
    KMRP_ERR_XREF = 9,
    KMRP_ERR_STATE = 10,
    KMRP_ERR_CLOSED = 11,
    KMRP_ERR_FULL = 12,
    KMRP_ERR_NOTFOUND = 13,
    KMRP_ERR_LEGACY = 14,
    KMRP_ERR_VALIDATE = 15,
    KMRP_ERR_EXPORT = 16,
    KMRP_ERR_RECOVER = 17,
    KMRP_ERR_OPTS = 18,
    KMRP_ERR_AGAIN = 19,
    KMRP_ERR_INTERNAL = 20
} kmrp_status;

typedef struct kmrp_diag {
    kmrp_status code;
    uint32_t    section_tag;
    uint32_t    record_id;
    uint32_t    offset;
    char        message[192];
} kmrp_diag;

const char *kmrp_status_string(kmrp_status st);
void        kmrp_diag_clear(kmrp_diag *d);
void        kmrp_diag_set(kmrp_diag *d, kmrp_status code, uint32_t tag,
                          uint32_t record_id, uint32_t offset, const char *fmt, ...);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_KMRP_ERR_H */
