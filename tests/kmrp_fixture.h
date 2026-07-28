#ifndef KMRP_FIXTURE_H
#define KMRP_FIXTURE_H

#include <stddef.h>
#include <stdint.h>

typedef struct kmrp_fixture_buf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} kmrp_fixture_buf;

void kmrp_fixture_buf_init(kmrp_fixture_buf *b);
void kmrp_fixture_buf_free(kmrp_fixture_buf *b);

/*
 * Build a valid little-endian KMRP v2 package.
 * worklogs/faults/parts control table sizes; include_ext adds EXTN;
 * legacy builds v1 with older worklog packing.
 */
int kmrp_fixture_build(kmrp_fixture_buf *out, uint32_t worklogs,
                       uint32_t faults, uint32_t parts, uint32_t xrefs,
                       int include_sensors, int include_ext, int include_idx,
                       int legacy, uint32_t seed);

/* Append raw EXTN payload bytes suitable for kmrp_ingest_extension. */
int kmrp_fixture_make_extn_blob(kmrp_fixture_buf *out, uint32_t nrecs,
                                uint32_t seed);

#endif
