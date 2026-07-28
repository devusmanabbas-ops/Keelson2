/* Soft package recovery: tag scan, directory rebuild, best-effort parse. */
#ifndef KEELSON_INTERNAL_RECOVER_H
#define KEELSON_INTERNAL_RECOVER_H

#include "keelson/keelson.h"
#include "session.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kmrp_recover_report {
    uint32_t tags_found;
    uint32_t sections_rebuilt;
    uint32_t records_recovered;
    uint32_t skipped_bytes;
    uint32_t warnings;
    int      used_soft_path;
} kmrp_recover_report;

void kmrp_recover_report_clear(kmrp_recover_report *r);

/*
 * Soft recovery entry: copy bytes into the session package buffer, scan for
 * known section tags, rebuild a directory-ish structure, and best-effort
 * decode. Prefer when the normal framing path fails.
 */
kmrp_status kmrp_recover_from_bytes(kmrp_session *s, const uint8_t *data,
                                    size_t len);

kmrp_status kmrp_recover_from_bytes_ex(kmrp_session *s, const uint8_t *data,
                                       size_t len, kmrp_recover_report *rep);

/* Public wrapper (keelson.h). */
kmrp_status kmrp_recover_package(kmrp_session *s, const uint8_t *data,
                                 size_t len);

/* Scan raw bytes for known four-byte section tags (ASCII on-wire order). */
uint32_t kmrp_recover_scan_tags(const uint8_t *data, size_t len,
                                uint32_t *offs_out, uint32_t *tags_out,
                                uint32_t max_out);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_RECOVER_H */
