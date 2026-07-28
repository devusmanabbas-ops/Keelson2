/* Structural validation of a decoded KMRP session. */
#ifndef KEELSON_INTERNAL_VALIDATE_H
#define KEELSON_INTERNAL_VALIDATE_H

#include "keelson/kmrp_err.h"
#include "session.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kmrp_validate_report {
    uint32_t string_issues;
    uint32_t time_issues;
    uint32_t severity_issues;
    uint32_t section_issues;
    uint32_t id_issues;
    uint32_t xref_issues;
    uint32_t warnings;
    uint32_t errors;
} kmrp_validate_report;

void kmrp_validate_report_clear(kmrp_validate_report *r);

/* Full structural pass; sets s->validated on success. */
kmrp_status kmrp_validate_session(kmrp_session *s);

/* Same as above but fills a detailed report (optional out). */
kmrp_status kmrp_validate_session_ex(kmrp_session *s, kmrp_validate_report *rep);

kmrp_status kmrp_validate_string_indices(kmrp_session *s, kmrp_validate_report *rep);
kmrp_status kmrp_validate_time_ordering(kmrp_session *s, kmrp_validate_report *rep);
kmrp_status kmrp_validate_severity_ranges(kmrp_session *s, kmrp_validate_report *rep);
kmrp_status kmrp_validate_section_agreements(kmrp_session *s,
                                             kmrp_validate_report *rep);
kmrp_status kmrp_validate_id_uniqueness(kmrp_session *s, kmrp_validate_report *rep);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_INTERNAL_VALIDATE_H */
