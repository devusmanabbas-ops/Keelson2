#include "strtab.h"

#include "endian_codec.h"
#include "slab.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

static uint32_t next_pow2(uint32_t v)
{
    uint32_t n = 1u;
    if (v == 0u)
        return 1u;
    while (n < v) {
        if (n > 0x80000000u)
            return 0u;
        n <<= 1;
    }
    return n;
}

int kmrp_str_utf8_ish(const uint8_t *p, size_t n)
{
    size_t i = 0;
    if (!p && n > 0u)
        return 0;

    while (i < n) {
        uint8_t c = p[i];

        if (c == 0u)
            return 0; /* embedded NUL not allowed in STRT payloads */

        if (c < 0x80u) {
            i += 1u;
            continue;
        }

        if ((c & 0xe0u) == 0xc0u) {
            if (i + 1u >= n)
                return 0;
            if ((p[i + 1u] & 0xc0u) != 0x80u)
                return 0;
            if (c < 0xc2u) /* overlong */
                return 0;
            i += 2u;
            continue;
        }

        if ((c & 0xf0u) == 0xe0u) {
            if (i + 2u >= n)
                return 0;
            if ((p[i + 1u] & 0xc0u) != 0x80u || (p[i + 2u] & 0xc0u) != 0x80u)
                return 0;
            if (c == 0xe0u && p[i + 1u] < 0xa0u)
                return 0;
            i += 3u;
            continue;
        }

        if ((c & 0xf8u) == 0xf0u) {
            if (i + 3u >= n)
                return 0;
            if ((p[i + 1u] & 0xc0u) != 0x80u ||
                (p[i + 2u] & 0xc0u) != 0x80u ||
                (p[i + 3u] & 0xc0u) != 0x80u)
                return 0;
            if (c > 0xf4u)
                return 0;
            if (c == 0xf0u && p[i + 1u] < 0x90u)
                return 0;
            i += 4u;
            continue;
        }

        return 0;
    }
    return 1;
}

int kmrp_str_bytes_printable(const uint8_t *p, size_t n)
{
    size_t i;

    if (!kmrp_str_utf8_ish(p, n))
        return 0;

    for (i = 0; i < n; i++) {
        uint8_t c = p[i];
        if (c < 0x20u) {
            /* Allow tab and common whitespace used in tech notes. */
            if (c != '\t' && c != '\n' && c != '\r')
                return 0;
        } else if (c == 0x7fu) {
            return 0;
        }
    }
    return 1;
}

kmrp_strtab *kmrp_strtab_create(void)
{
    kmrp_strtab *t = (kmrp_strtab *)calloc(1, sizeof(*t));
    return t;
}

void kmrp_strtab_destroy(kmrp_strtab *t)
{
    if (!t)
        return;
    free(t->entries);
    free(t->hash_slots);
    free(t);
}

void kmrp_strtab_reset(kmrp_strtab *t)
{
    if (!t)
        return;
    free(t->entries);
    free(t->hash_slots);
    memset(t, 0, sizeof(*t));
}

kmrp_status kmrp_strtab_reserve(kmrp_strtab *t, uint32_t n)
{
    kmrp_str_entry *ne;
    uint32_t hash_cap;
    uint32_t *hs;

    if (!t)
        return KMRP_ERR_STATE;
    if (n > KMRP_MAX_STRINGS)
        return KMRP_ERR_FULL;
    if (n <= t->capacity)
        return KMRP_OK;

    ne = (kmrp_str_entry *)realloc(t->entries, (size_t)n * sizeof(*ne));
    if (!ne)
        return KMRP_ERR_NOMEM;
    if (n > t->capacity)
        memset(ne + t->capacity, 0, (size_t)(n - t->capacity) * sizeof(*ne));
    t->entries = ne;
    t->capacity = n;

    hash_cap = next_pow2(n * 2u + 8u);
    if (hash_cap == 0u)
        return KMRP_ERR_FULL;
    hs = (uint32_t *)calloc(hash_cap, sizeof(uint32_t));
    if (!hs)
        return KMRP_ERR_NOMEM;
    free(t->hash_slots);
    t->hash_slots = hs;
    t->hash_mask = hash_cap - 1u;
    return KMRP_OK;
}

static kmrp_status strtab_rehash(kmrp_strtab *t)
{
    uint32_t i;
    uint32_t hash_cap;
    uint32_t *hs;

    if (!t)
        return KMRP_ERR_STATE;
    if (t->count == 0u)
        return KMRP_OK;

    hash_cap = next_pow2(t->count * 2u + 8u);
    if (hash_cap == 0u)
        return KMRP_ERR_FULL;
    hs = (uint32_t *)calloc(hash_cap, sizeof(uint32_t));
    if (!hs)
        return KMRP_ERR_NOMEM;

    for (i = 0; i < t->count; i++) {
        uint32_t slot = t->entries[i].hash & (hash_cap - 1u);
        uint32_t probes = 0u;
        while (hs[slot] != 0u) {
            slot = (slot + 1u) & (hash_cap - 1u);
            probes++;
            if (probes > hash_cap) {
                free(hs);
                return KMRP_ERR_INTERNAL;
            }
        }
        hs[slot] = i + 1u;
    }

    free(t->hash_slots);
    t->hash_slots = hs;
    t->hash_mask = hash_cap - 1u;
    return KMRP_OK;
}

static kmrp_status strtab_insert_hash(kmrp_strtab *t, uint32_t idx)
{
    uint32_t slot;
    uint32_t probes = 0u;

    if (!t || !t->hash_slots || idx >= t->count)
        return KMRP_ERR_STATE;

    slot = t->entries[idx].hash & t->hash_mask;
    while (t->hash_slots[slot] != 0u) {
        slot = (slot + 1u) & t->hash_mask;
        probes++;
        if (probes > t->hash_mask) {
            kmrp_status st = strtab_rehash(t);
            if (st != KMRP_OK)
                return st;
            slot = t->entries[idx].hash & t->hash_mask;
            probes = 0u;
        }
    }
    t->hash_slots[slot] = idx + 1u;
    return KMRP_OK;
}

kmrp_status kmrp_strtab_decode(kmrp_strtab *t, kmrp_session *s,
                               const uint8_t *blob, size_t len,
                               kmrp_endian endian)
{
    uint32_t count = 0u;
    size_t off = 0u;
    uint32_t i;
    kmrp_status st;

    if (!t || !s || !blob)
        return KMRP_ERR_STATE;

    kmrp_strtab_reset(t);

    if (len < 4u) {
        kmrp_diag_set(&s->diag, KMRP_ERR_FORMAT, KMRP_TAG_STRT, 0u, 0u,
                      "STRT too short for count field");
        return KMRP_ERR_FORMAT;
    }

    kmrp_decode_u32(endian, blob, &count);
    off = 4u;

    if (count > KMRP_MAX_STRINGS) {
        kmrp_diag_set(&s->diag, KMRP_ERR_FULL, KMRP_TAG_STRT, 0u, 0u,
                      "string count %u exceeds max %u", count, KMRP_MAX_STRINGS);
        return KMRP_ERR_FULL;
    }

    st = kmrp_strtab_reserve(t, count ? count : 1u);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, KMRP_TAG_STRT, 0u, 0u,
                      "failed to reserve string table");
        return st;
    }

    for (i = 0; i < count; i++) {
        uint16_t slen = 0u;
        const uint8_t *sp;
        char *copy;
        kmrp_handle h;
        size_t need;

        if (off + 2u > len) {
            kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_STRT, i,
                          (uint32_t)off, "truncated string length at index %u", i);
            return KMRP_ERR_RANGE;
        }
        kmrp_decode_u16(endian, blob + off, &slen);
        off += 2u;

        if (off + (size_t)slen > len) {
            kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_STRT, i,
                          (uint32_t)off,
                          "string %u length %u exceeds remaining blob",
                          i, (unsigned)slen);
            return KMRP_ERR_RANGE;
        }

        sp = blob + off;
        if (slen > 0u && !kmrp_str_bytes_printable(sp, slen)) {
            kmrp_diag_set(&s->diag, KMRP_ERR_FORMAT, KMRP_TAG_STRT, i,
                          (uint32_t)off,
                          "string %u failed printable UTF-8 validation", i);
            return KMRP_ERR_FORMAT;
        }

        need = (size_t)slen + 1u;
        st = kmrp_slab_alloc(&s->slab, KMRP_REC_STRING, i, need, &h,
                             (void **)&copy);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_STRT, i, (uint32_t)off,
                          "slab alloc failed for string %u", i);
            return st;
        }
        kmrp_session_note_slab_activity(s);

        if (slen > 0u)
            memcpy(copy, sp, slen);
        copy[slen] = '\0';

        t->entries[i].ptr = copy;
        t->entries[i].len = slen;
        t->entries[i].hash = kmrp_fnv1a32(sp, slen);
        t->entries[i].handle = h;
        t->count = i + 1u;

        st = strtab_insert_hash(t, i);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_STRT, i, (uint32_t)off,
                          "hash insert failed for string %u", i);
            return st;
        }

        off += slen;
        s->stats.records_decoded += 1u;
    }

    if (off < len) {
        /* Trailing padding is tolerated if zero-filled or small. */
        size_t rem = len - off;
        size_t j;
        for (j = 0; j < rem; j++) {
            if (blob[off + j] != 0u) {
                kmrp_diag_set(&s->diag, KMRP_ERR_FORMAT, KMRP_TAG_STRT, count,
                              (uint32_t)off,
                              "non-zero trailing bytes in STRT (%zu left)", rem);
                return KMRP_ERR_FORMAT;
            }
        }
    }

    return KMRP_OK;
}

kmrp_status kmrp_strtab_resolve_session(kmrp_strtab *t, kmrp_session *s)
{
    if (!t || !s)
        return KMRP_ERR_STATE;
    s->strtab = t;
    t->resolved = 1;
    return KMRP_OK;
}

kmrp_status kmrp_strtab_get(const kmrp_strtab *t, uint32_t idx,
                            const char **out, size_t *len_out)
{
    if (!t || !out)
        return KMRP_ERR_STATE;
    if (idx >= t->count) {
        *out = NULL;
        if (len_out)
            *len_out = 0;
        return KMRP_ERR_NOTFOUND;
    }
    *out = t->entries[idx].ptr;
    if (len_out)
        *len_out = t->entries[idx].len;
    return KMRP_OK;
}

kmrp_status kmrp_strtab_lookup_hash(const kmrp_strtab *t, uint32_t hash,
                                    const char *bytes, size_t len,
                                    uint32_t *idx_out)
{
    uint32_t slot;
    uint32_t probes = 0u;

    if (!t || !idx_out)
        return KMRP_ERR_STATE;
    if (!t->hash_slots || t->count == 0u)
        return KMRP_ERR_NOTFOUND;

    slot = hash & t->hash_mask;
    while (t->hash_slots[slot] != 0u) {
        uint32_t idx = t->hash_slots[slot] - 1u;
        const kmrp_str_entry *e = &t->entries[idx];
        if (e->hash == hash && e->len == (uint32_t)len &&
            (len == 0u || (bytes && memcmp(e->ptr, bytes, len) == 0))) {
            *idx_out = idx;
            return KMRP_OK;
        }
        slot = (slot + 1u) & t->hash_mask;
        probes++;
        if (probes > t->hash_mask)
            break;
    }
    return KMRP_ERR_NOTFOUND;
}

int kmrp_strtab_index_valid(const kmrp_strtab *t, uint32_t idx)
{
    return t && idx < t->count && t->entries[idx].ptr != NULL;
}

uint32_t kmrp_strtab_count(const kmrp_strtab *t)
{
    return t ? t->count : 0u;
}
