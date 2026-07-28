/* Derived snapshot metadata: handle lists + generation, not a slab deep copy. */
#ifndef KEELSON_INTERNAL_CHECKPOINT_H
#define KEELSON_INTERNAL_CHECKPOINT_H

#include "keelson/keelson.h"
#include "session.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kmrp_checkpoint {
    int      valid;
    uint32_t epoch;
    uint32_t slab_generation;
    uint64_t package_id;
    uint32_t created_utc;
    uint32_t package_len;
    int      legacy;
    int      index_ready;
    int      xrefs_ready;
    int      validated;

    kmrp_handle aircraft;
    kmrp_handle meta;

    kmrp_handle *worklogs;
    uint32_t     worklog_len;
    kmrp_handle *faults;
    uint32_t     fault_len;
    kmrp_handle *parts;
    uint32_t     part_len;
    kmrp_handle *xrefs;
    uint32_t     xref_len;
    kmrp_handle *sensors;
    uint32_t     sensor_len;
    kmrp_handle *exts;
    uint32_t     ext_len;

    char epoch_note[96];
};

typedef struct kmrp_checkpoint kmrp_checkpoint;

kmrp_checkpoint *kmrp_checkpoint_create(void);
void             kmrp_checkpoint_destroy(kmrp_checkpoint *cp);
void             kmrp_checkpoint_clear(kmrp_checkpoint *cp);

/* Public API also declared in keelson.h. */
kmrp_status kmrp_checkpoint_save(kmrp_session *s);
kmrp_status kmrp_checkpoint_restore(kmrp_session *s);

int      kmrp_checkpoint_valid(const kmrp_checkpoint *cp);
uint32_t kmrp_checkpoint_observed_generation(const kmrp_checkpoint *cp);
uint64_t kmrp_checkpoint_package_id(const kmrp_checkpoint *cp);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_CHECKPOINT_H */
