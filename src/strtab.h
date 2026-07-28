/* Interned string table decoded from the STRT section. */
#ifndef KEELSON_INTERNAL_STRTAB_H
#define KEELSON_INTERNAL_STRTAB_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"
#include "session.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kmrp_str_entry {
    const char *ptr;   /* NUL-terminated, slab- or table-owned */
    uint32_t    len;   /* bytes before NUL */
    uint32_t    hash;  /* FNV-1a of raw bytes */
    kmrp_handle handle;
} kmrp_str_entry;

typedef struct kmrp_strtab {
    kmrp_str_entry *entries;
    uint32_t        count;
    uint32_t        capacity;
    uint32_t       *hash_slots; /* open-addressed index -> entry index+1 */
    uint32_t        hash_mask;  /* capacity-1, power of two */
    int             resolved;
} kmrp_strtab;

kmrp_strtab *kmrp_strtab_create(void);
void         kmrp_strtab_destroy(kmrp_strtab *t);
void         kmrp_strtab_reset(kmrp_strtab *t);

kmrp_status  kmrp_strtab_reserve(kmrp_strtab *t, uint32_t n);

/* Decode STRT blob: u32 count, then (u16 len + bytes) * count. */
kmrp_status  kmrp_strtab_decode(kmrp_strtab *t, kmrp_session *s,
                                const uint8_t *blob, size_t len,
                                kmrp_endian endian);

/* Resolve table into session: sets s->strtab and marks resolved. */
kmrp_status  kmrp_strtab_resolve_session(kmrp_strtab *t, kmrp_session *s);

kmrp_status  kmrp_strtab_get(const kmrp_strtab *t, uint32_t idx,
                             const char **out, size_t *len_out);
kmrp_status  kmrp_strtab_lookup_hash(const kmrp_strtab *t, uint32_t hash,
                                     const char *bytes, size_t len,
                                     uint32_t *idx_out);

int          kmrp_strtab_index_valid(const kmrp_strtab *t, uint32_t idx);
uint32_t     kmrp_strtab_count(const kmrp_strtab *t);

/* Printable UTF-8-ish validation (ASCII + well-formed multi-byte). */
int          kmrp_str_bytes_printable(const uint8_t *p, size_t n);
int          kmrp_str_utf8_ish(const uint8_t *p, size_t n);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_STRTAB_H */
