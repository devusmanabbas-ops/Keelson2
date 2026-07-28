/* Section directory: parse, validate, and query KMRP section table. */
#ifndef KEELSON_INTERNAL_SECTION_DIR_H
#define KEELSON_INTERNAL_SECTION_DIR_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kmrp_section_dir {
    kmrp_sect_ent entries[KMRP_MAX_SECTIONS];
    uint32_t      count;
    uint32_t      table_off;
    uint32_t      table_bytes;
    kmrp_endian   endian;
    int           validated;
    uint32_t      present_mask; /* bit i set if known tag present */
} kmrp_section_dir;

void        kmrp_section_dir_init(kmrp_section_dir *dir);
void        kmrp_section_dir_clear(kmrp_section_dir *dir);

kmrp_status kmrp_section_dir_parse(kmrp_section_dir *dir, const uint8_t *pkg,
                                   size_t pkg_len, const kmrp_file_header *hdr,
                                   kmrp_endian endian, kmrp_diag *diag);

kmrp_status kmrp_section_dir_validate(kmrp_section_dir *dir, size_t pkg_len,
                                      kmrp_diag *diag);

const kmrp_sect_ent *kmrp_section_dir_find(const kmrp_section_dir *dir,
                                           uint32_t tag);
const kmrp_sect_ent *kmrp_section_dir_at(const kmrp_section_dir *dir,
                                         uint32_t index);

int  kmrp_section_dir_has(const kmrp_section_dir *dir, uint32_t tag);
int  kmrp_section_dir_count_tag(const kmrp_section_dir *dir, uint32_t tag);

typedef int (*kmrp_section_iter_fn)(const kmrp_sect_ent *ent, uint32_t index,
                                    void *user);

kmrp_status kmrp_section_dir_foreach(const kmrp_section_dir *dir,
                                     kmrp_section_iter_fn fn, void *user);

/* Range: [offset, offset+length) must sit inside [0, pkg_len). */
int kmrp_section_dir_range_ok(const kmrp_sect_ent *ent, size_t pkg_len);

/* Detect pairwise overlaps between section payloads (FOOT may be excepted). */
kmrp_status kmrp_section_dir_check_overlaps(const kmrp_section_dir *dir,
                                            int allow_footer_overlap,
                                            kmrp_diag *diag);

/* Verify section payload CRC32 against ent->crc32 when non-zero. */
kmrp_status kmrp_section_dir_verify_crc(const kmrp_section_dir *dir,
                                        const uint8_t *pkg, size_t pkg_len,
                                        uint32_t tag, kmrp_diag *diag);

kmrp_status kmrp_section_dir_verify_all_crc(const kmrp_section_dir *dir,
                                            const uint8_t *pkg, size_t pkg_len,
                                            kmrp_diag *diag);

/* Aggregate CRC over the raw section directory table bytes. */
uint32_t kmrp_section_dir_table_crc(const uint8_t *pkg, size_t pkg_len,
                                    const kmrp_file_header *hdr);

/* Ordered dependency helpers used by the parse state machine. */
int kmrp_section_tag_priority(uint32_t tag);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_SECTION_DIR_H */
