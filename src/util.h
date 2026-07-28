#ifndef KEELSON_INTERNAL_UTIL_H
#define KEELSON_INTERNAL_UTIL_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static inline uint16_t kmrp_read_u16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t kmrp_read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t kmrp_read_u64_le(const uint8_t *p)
{
    return (uint64_t)kmrp_read_u32_le(p) |
           ((uint64_t)kmrp_read_u32_le(p + 4) << 32);
}

static inline uint16_t kmrp_read_u16_be(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

static inline uint32_t kmrp_read_u32_be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static inline uint64_t kmrp_read_u64_be(const uint8_t *p)
{
    return ((uint64_t)kmrp_read_u32_be(p) << 32) | kmrp_read_u32_be(p + 4);
}

static inline void kmrp_write_u16_le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static inline void kmrp_write_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static inline void kmrp_write_u64_le(uint8_t *p, uint64_t v)
{
    kmrp_write_u32_le(p, (uint32_t)(v & 0xffffffffu));
    kmrp_write_u32_le(p + 4, (uint32_t)((v >> 32) & 0xffffffffu));
}

static inline int kmrp_overflow_add_u32(uint32_t a, uint32_t b, uint32_t *out)
{
    uint32_t s = a + b;
    if (s < a)
        return 1;
    *out = s;
    return 0;
}

static inline int kmrp_overflow_mul_u32(uint32_t a, uint32_t b, uint32_t *out)
{
    uint64_t p = (uint64_t)a * (uint64_t)b;
    if (p > 0xffffffffu)
        return 1;
    *out = (uint32_t)p;
    return 0;
}

static inline size_t kmrp_align_up(size_t v, size_t a)
{
    size_t m = a - 1u;
    return (v + m) & ~m;
}

static inline int kmrp_tag_is_known(uint32_t tag)
{
    switch (tag) {
    case KMRP_TAG_STRT:
    case KMRP_TAG_ACFT:
    case KMRP_TAG_WLOG:
    case KMRP_TAG_FCOD:
    case KMRP_TAG_PART:
    case KMRP_TAG_XRIF:
    case KMRP_TAG_SENS:
    case KMRP_TAG_META:
    case KMRP_TAG_IDX1:
    case KMRP_TAG_EXTN:
    case KMRP_TAG_FOOT:
        return 1;
    default:
        return 0;
    }
}

uint32_t kmrp_crc32(const void *data, size_t len);
uint32_t kmrp_crc32_update(uint32_t crc, const void *data, size_t len);
uint32_t kmrp_fnv1a32(const void *data, size_t len);

int kmrp_mem_eq_safe(const void *a, const void *b, size_t n);

#endif /* KEELSON_INTERNAL_UTIL_H */
