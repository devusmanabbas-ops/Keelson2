#include "util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t kmrp_crc_table[256];
static int kmrp_crc_ready;

static void kmrp_crc_init(void)
{
    uint32_t i, j, c;
    if (kmrp_crc_ready)
        return;
    for (i = 0; i < 256u; i++) {
        c = i;
        for (j = 0; j < 8u; j++) {
            if (c & 1u)
                c = 0xEDB88320u ^ (c >> 1);
            else
                c >>= 1;
        }
        kmrp_crc_table[i] = c;
    }
    kmrp_crc_ready = 1;
}

uint32_t kmrp_crc32_update(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    size_t i;
    kmrp_crc_init();
    crc = ~crc;
    for (i = 0; i < len; i++)
        crc = kmrp_crc_table[(crc ^ p[i]) & 0xffu] ^ (crc >> 8);
    return ~crc;
}

uint32_t kmrp_crc32(const void *data, size_t len)
{
    return kmrp_crc32_update(0u, data, len);
}

uint32_t kmrp_fnv1a32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

int kmrp_mem_eq_safe(const void *a, const void *b, size_t n)
{
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    uint8_t diff = 0;
    size_t i;
    for (i = 0; i < n; i++)
        diff |= (uint8_t)(x[i] ^ y[i]);
    return diff == 0;
}

const char *kmrp_status_string(kmrp_status st)
{
    switch (st) {
    case KMRP_OK: return "ok";
    case KMRP_ERR_IO: return "io";
    case KMRP_ERR_NOMEM: return "nomem";
    case KMRP_ERR_RANGE: return "range";
    case KMRP_ERR_FORMAT: return "format";
    case KMRP_ERR_MAGIC: return "magic";
    case KMRP_ERR_VERSION: return "version";
    case KMRP_ERR_CHECKSUM: return "checksum";
    case KMRP_ERR_SECTION: return "section";
    case KMRP_ERR_XREF: return "xref";
    case KMRP_ERR_STATE: return "state";
    case KMRP_ERR_CLOSED: return "closed";
    case KMRP_ERR_FULL: return "full";
    case KMRP_ERR_NOTFOUND: return "notfound";
    case KMRP_ERR_LEGACY: return "legacy";
    case KMRP_ERR_VALIDATE: return "validate";
    case KMRP_ERR_EXPORT: return "export";
    case KMRP_ERR_RECOVER: return "recover";
    case KMRP_ERR_OPTS: return "opts";
    case KMRP_ERR_AGAIN: return "again";
    case KMRP_ERR_INTERNAL: return "internal";
    default: return "unknown";
    }
}

void kmrp_diag_clear(kmrp_diag *d)
{
    if (!d)
        return;
    memset(d, 0, sizeof(*d));
}

void kmrp_diag_set(kmrp_diag *d, kmrp_status code, uint32_t tag,
                   uint32_t record_id, uint32_t offset, const char *fmt, ...)
{
    va_list ap;
    if (!d)
        return;
    d->code = code;
    d->section_tag = tag;
    d->record_id = record_id;
    d->offset = offset;
    d->message[0] = '\0';
    if (!fmt)
        return;
    va_start(ap, fmt);
    (void)vsnprintf(d->message, sizeof(d->message), fmt, ap);
    va_end(ap);
}
