/* Top-level package parse state machine. */
#ifndef KEELSON_INTERNAL_PARSE_SM_H
#define KEELSON_INTERNAL_PARSE_SM_H

#include "keelson/kmrp_err.h"
#include "session.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum kmrp_parse_phase {
    KMRP_PARSE_INIT = 0,
    KMRP_PARSE_HEADER = 1,
    KMRP_PARSE_DIRECTORY = 2,
    KMRP_PARSE_STRT = 3,
    KMRP_PARSE_IDENTITY = 4, /* ACFT + META */
    KMRP_PARSE_TABLES = 5,   /* WLOG, FCOD, PART */
    KMRP_PARSE_XRIF = 6,
    KMRP_PARSE_AUX = 7,      /* SENS, EXTN, IDX1 */
    KMRP_PARSE_FOOT = 8,
    KMRP_PARSE_DONE = 9,
    KMRP_PARSE_ERROR = 10
} kmrp_parse_phase;

typedef struct kmrp_parse_sm {
    kmrp_parse_phase phase;
    uint32_t         sections_seen;
    uint32_t         last_tag;
    kmrp_status      status;
} kmrp_parse_sm;

void        kmrp_parse_sm_init(kmrp_parse_sm *sm);
const char *kmrp_parse_phase_name(kmrp_parse_phase p);

/*
 * Coordinate header → directory → sections in dependency order:
 *   STRT first, then ACFT/META, then WLOG/FCOD/PART, then XRIF,
 *   then SENS/EXTN/IDX1, finally FOOT.
 */
kmrp_status kmrp_parse_package(kmrp_session *s);

/* Step helpers exposed for testing / recovery paths. */
kmrp_status kmrp_parse_run_phase(kmrp_session *s, kmrp_parse_sm *sm,
                                 kmrp_parse_phase phase);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_PARSE_SM_H */
