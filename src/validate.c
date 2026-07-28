#include "validate.h"

#include "section_dir.h"
#include "slab.h"
#include "strtab.h"

#include <string.h>

void kmrp_validate_report_clear(kmrp_validate_report *r)
{
    if (!r)
        return;
    memset(r, 0, sizeof(*r));
}

static void note_err(kmrp_validate_report *rep, kmrp_session *s,
                     kmrp_status code, uint32_t tag, uint32_t id,
                     uint32_t off, const char *msg)
{
    if (rep)
        rep->errors += 1u;
    if (s)
        kmrp_diag_set(&s->diag, code, tag, id, off, "%s", msg ? msg : "validate");
}

static void note_warn(kmrp_validate_report *rep, kmrp_session *s)
{
    if (rep)
        rep->warnings += 1u;
    if (s)
        s->stats.validation_warnings += 1u;
}

static int str_ok(const kmrp_session *s, uint32_t idx)
{
    if (idx == 0u)
        return 1; /* 0 = empty / unset */
    if (!s->strtab)
        return idx < KMRP_MAX_STRINGS;
    return kmrp_strtab_index_valid(s->strtab, idx);
}

kmrp_status kmrp_validate_string_indices(kmrp_session *s,
                                         kmrp_validate_report *rep)
{
    uint32_t i;
    uint32_t issues = 0u;

    if (!s)
        return KMRP_ERR_STATE;

    if (kmrp_slab_handle_live(&s->slab, s->aircraft)) {
        const kmrp_aircraft *a =
            (const kmrp_aircraft *)kmrp_slab_ptr(&s->slab, s->aircraft);
        if (a) {
            if (!str_ok(s, a->tail_str) || !str_ok(s, a->type_str) ||
                !str_ok(s, a->serial_str) || !str_ok(s, a->operator_str)) {
                issues += 1u;
                note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_ACFT, 0u, 0u,
                         "aircraft string index out of range");
            }
        }
    }

    if (kmrp_slab_handle_live(&s->slab, s->meta)) {
        const kmrp_meta *m =
            (const kmrp_meta *)kmrp_slab_ptr(&s->slab, s->meta);
        if (m) {
            if (!str_ok(s, m->facility_str) || !str_ok(s, m->tool_str) ||
                !str_ok(s, m->inspector_str) || !str_ok(s, m->notes_str)) {
                issues += 1u;
                note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_META, 0u, 0u,
                         "meta string index out of range");
            }
        }
    }

    for (i = 0; i < s->worklog_len; i++) {
        const kmrp_worklog *w =
            (const kmrp_worklog *)kmrp_slab_ptr(&s->slab, s->worklogs[i]);
        if (!w)
            continue;
        if (!str_ok(s, w->station_str) || !str_ok(s, w->tech_str) ||
            !str_ok(s, w->description_str)) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_WLOG, w->id, i,
                     "worklog string index out of range");
        }
    }

    for (i = 0; i < s->fault_len; i++) {
        const kmrp_fault *f =
            (const kmrp_fault *)kmrp_slab_ptr(&s->slab, s->faults[i]);
        if (!f)
            continue;
        if (!str_ok(s, f->code_str) || !str_ok(s, f->message_str) ||
            !str_ok(s, f->system_str)) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_FCOD, f->id, i,
                     "fault string index out of range");
        }
    }

    for (i = 0; i < s->part_len; i++) {
        const kmrp_part *p =
            (const kmrp_part *)kmrp_slab_ptr(&s->slab, s->parts[i]);
        if (!p)
            continue;
        if (!str_ok(s, p->part_no_str) || !str_ok(s, p->serial_str) ||
            !str_ok(s, p->lot_str) || !str_ok(s, p->vendor_str)) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_PART, p->id, i,
                     "part string index out of range");
        }
    }

    for (i = 0; i < s->xref_len; i++) {
        const kmrp_xref *x =
            (const kmrp_xref *)kmrp_slab_ptr(&s->slab, s->xrefs[i]);
        if (!x)
            continue;
        if (!str_ok(s, x->note_str)) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_XRIF, x->id, i,
                     "xref note string index out of range");
        }
    }

    for (i = 0; i < s->sensor_len; i++) {
        const kmrp_sensor_hdr *h =
            (const kmrp_sensor_hdr *)kmrp_slab_ptr(&s->slab, s->sensors[i]);
        if (!h)
            continue;
        if (!str_ok(s, h->channel_str) || !str_ok(s, h->unit_str)) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_SENS, h->id, i,
                     "sensor string index out of range");
        }
    }

    if (rep)
        rep->string_issues = issues;
    return issues ? KMRP_ERR_VALIDATE : KMRP_OK;
}

kmrp_status kmrp_validate_time_ordering(kmrp_session *s,
                                        kmrp_validate_report *rep)
{
    uint32_t i;
    uint32_t issues = 0u;

    if (!s)
        return KMRP_ERR_STATE;

    for (i = 0; i < s->worklog_len; i++) {
        const kmrp_worklog *w =
            (const kmrp_worklog *)kmrp_slab_ptr(&s->slab, s->worklogs[i]);
        if (!w)
            continue;
        if (w->closed_utc != 0u && w->opened_utc != 0u &&
            w->closed_utc < w->opened_utc) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_WLOG, w->id, i,
                     "worklog closed_utc before opened_utc");
        }
    }

    if (kmrp_slab_handle_live(&s->slab, s->aircraft)) {
        const kmrp_aircraft *a =
            (const kmrp_aircraft *)kmrp_slab_ptr(&s->slab, s->aircraft);
        if (a && a->last_mx_utc != 0u) {
            for (i = 0; i < s->worklog_len; i++) {
                const kmrp_worklog *w =
                    (const kmrp_worklog *)kmrp_slab_ptr(&s->slab, s->worklogs[i]);
                if (!w || w->opened_utc == 0u)
                    continue;
                /* Soft: work opened far after last_mx is only a warning. */
                if (w->opened_utc + 86400u * 3650u < a->last_mx_utc) {
                    note_warn(rep, s);
                }
            }
        }
    }

    for (i = 0; i < s->fault_len; i++) {
        const kmrp_fault *f =
            (const kmrp_fault *)kmrp_slab_ptr(&s->slab, s->faults[i]);
        if (!f || f->raised_utc == 0u)
            continue;
        if (f->correlated_work != 0u) {
            uint32_t j;
            for (j = 0; j < s->worklog_len; j++) {
                const kmrp_worklog *w =
                    (const kmrp_worklog *)kmrp_slab_ptr(&s->slab, s->worklogs[j]);
                if (!w || w->id != f->correlated_work)
                    continue;
                if (w->opened_utc != 0u && f->raised_utc > w->closed_utc &&
                    w->closed_utc != 0u) {
                    note_warn(rep, s);
                }
                break;
            }
        }
    }

    if (rep)
        rep->time_issues = issues;
    return issues ? KMRP_ERR_VALIDATE : KMRP_OK;
}

kmrp_status kmrp_validate_severity_ranges(kmrp_session *s,
                                          kmrp_validate_report *rep)
{
    uint32_t i;
    uint32_t issues = 0u;

    if (!s)
        return KMRP_ERR_STATE;

    for (i = 0; i < s->worklog_len; i++) {
        const kmrp_worklog *w =
            (const kmrp_worklog *)kmrp_slab_ptr(&s->slab, s->worklogs[i]);
        if (!w)
            continue;
        /* severity: 0..5 typical; status: 0..7 */
        if (w->severity > 5u) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_WLOG, w->id, i,
                     "worklog severity out of range");
        }
        if (w->status > 7u) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_WLOG, w->id, i,
                     "worklog status out of range");
        }
    }

    for (i = 0; i < s->fault_len; i++) {
        const kmrp_fault *f =
            (const kmrp_fault *)kmrp_slab_ptr(&s->slab, s->faults[i]);
        if (!f)
            continue;
        if (f->class_code > 15u) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_FCOD, f->id, i,
                     "fault class_code out of range");
        }
        if (f->phase > 8u) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_FCOD, f->id, i,
                     "fault phase out of range");
        }
    }

    for (i = 0; i < s->part_len; i++) {
        const kmrp_part *p =
            (const kmrp_part *)kmrp_slab_ptr(&s->slab, s->parts[i]);
        if (!p)
            continue;
        if (p->condition > 10u) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_PART, p->id, i,
                     "part condition out of range");
        }
        if (p->unit > 32u) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_PART, p->id, i,
                     "part unit out of range");
        }
    }

    for (i = 0; i < s->sensor_len; i++) {
        const kmrp_sensor_hdr *h =
            (const kmrp_sensor_hdr *)kmrp_slab_ptr(&s->slab, s->sensors[i]);
        if (!h)
            continue;
        if (h->sample_format < 1u || h->sample_format > 3u) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_SENS, h->id, i,
                     "sensor sample_format out of range");
        }
        if (h->sample_bytes > KMRP_MAX_SAMPLE_BYTES) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_SENS, h->id, i,
                     "sensor sample_bytes exceeds limit");
        }
    }

    if (rep)
        rep->severity_issues = issues;
    return issues ? KMRP_ERR_VALIDATE : KMRP_OK;
}

kmrp_status kmrp_validate_section_agreements(kmrp_session *s,
                                             kmrp_validate_report *rep)
{
    uint32_t issues = 0u;
    const kmrp_sect_ent *ent;

    if (!s)
        return KMRP_ERR_STATE;
    if (!s->dir) {
        if (rep)
            rep->section_issues = 1u;
        note_err(rep, s, KMRP_ERR_SECTION, 0u, 0u, 0u, "missing section directory");
        return KMRP_ERR_SECTION;
    }

    ent = kmrp_section_dir_find(s->dir, KMRP_TAG_WLOG);
    if (ent && ent->record_count != 0u && ent->record_count != s->worklog_len) {
        issues += 1u;
        note_err(rep, s, KMRP_ERR_SECTION, KMRP_TAG_WLOG, 0u, ent->offset,
                 "WLOG record_count disagrees with decoded worklogs");
    }

    ent = kmrp_section_dir_find(s->dir, KMRP_TAG_FCOD);
    if (ent && ent->record_count != 0u && ent->record_count != s->fault_len) {
        issues += 1u;
        note_err(rep, s, KMRP_ERR_SECTION, KMRP_TAG_FCOD, 0u, ent->offset,
                 "FCOD record_count disagrees with decoded faults");
    }

    ent = kmrp_section_dir_find(s->dir, KMRP_TAG_PART);
    if (ent && ent->record_count != 0u && ent->record_count != s->part_len) {
        issues += 1u;
        note_err(rep, s, KMRP_ERR_SECTION, KMRP_TAG_PART, 0u, ent->offset,
                 "PART record_count disagrees with decoded parts");
    }

    ent = kmrp_section_dir_find(s->dir, KMRP_TAG_XRIF);
    if (ent && ent->record_count != 0u && ent->record_count != s->xref_len) {
        issues += 1u;
        note_err(rep, s, KMRP_ERR_SECTION, KMRP_TAG_XRIF, 0u, ent->offset,
                 "XRIF record_count disagrees with decoded xrefs");
    }

    ent = kmrp_section_dir_find(s->dir, KMRP_TAG_SENS);
    if (ent && ent->record_count != 0u && ent->record_count != s->sensor_len) {
        issues += 1u;
        note_err(rep, s, KMRP_ERR_SECTION, KMRP_TAG_SENS, 0u, ent->offset,
                 "SENS record_count disagrees with decoded sensors");
    }

    ent = kmrp_section_dir_find(s->dir, KMRP_TAG_STRT);
    if (ent && s->strtab) {
        uint32_t sc = kmrp_strtab_count(s->strtab);
        if (ent->record_count != 0u && ent->record_count != sc) {
            issues += 1u;
            note_err(rep, s, KMRP_ERR_SECTION, KMRP_TAG_STRT, 0u, ent->offset,
                     "STRT record_count disagrees with string table");
        }
    }

    /* Require core sections for a usable package when directory is present. */
    if (s->dir->validated) {
        if (!kmrp_section_dir_has(s->dir, KMRP_TAG_STRT)) {
            note_warn(rep, s);
        }
        if (!kmrp_section_dir_has(s->dir, KMRP_TAG_ACFT) &&
            !kmrp_slab_handle_live(&s->slab, s->aircraft)) {
            note_warn(rep, s);
        }
    }

    if (s->worklog_len > KMRP_MAX_WORKLOG || s->fault_len > KMRP_MAX_FAULTS ||
        s->part_len > KMRP_MAX_PARTS || s->xref_len > KMRP_MAX_XREFS ||
        s->sensor_len > KMRP_MAX_SENSORS) {
        issues += 1u;
        note_err(rep, s, KMRP_ERR_FULL, 0u, 0u, 0u,
                 "decoded table exceeds KMRP maximum");
    }

    if (rep)
        rep->section_issues = issues;
    return issues ? KMRP_ERR_VALIDATE : KMRP_OK;
}

kmrp_status kmrp_validate_id_uniqueness(kmrp_session *s,
                                        kmrp_validate_report *rep)
{
    uint32_t i;
    uint32_t j;
    uint32_t issues = 0u;

    if (!s)
        return KMRP_ERR_STATE;

    for (i = 0; i < s->worklog_len; i++) {
        const kmrp_worklog *a =
            (const kmrp_worklog *)kmrp_slab_ptr(&s->slab, s->worklogs[i]);
        if (!a)
            continue;
        for (j = i + 1u; j < s->worklog_len; j++) {
            const kmrp_worklog *b =
                (const kmrp_worklog *)kmrp_slab_ptr(&s->slab, s->worklogs[j]);
            if (b && a->id == b->id) {
                issues += 1u;
                note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_WLOG, a->id, j,
                         "duplicate worklog id");
            }
        }
    }

    for (i = 0; i < s->fault_len; i++) {
        const kmrp_fault *a =
            (const kmrp_fault *)kmrp_slab_ptr(&s->slab, s->faults[i]);
        if (!a)
            continue;
        for (j = i + 1u; j < s->fault_len; j++) {
            const kmrp_fault *b =
                (const kmrp_fault *)kmrp_slab_ptr(&s->slab, s->faults[j]);
            if (b && a->id == b->id) {
                issues += 1u;
                note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_FCOD, a->id, j,
                         "duplicate fault id");
            }
        }
    }

    for (i = 0; i < s->part_len; i++) {
        const kmrp_part *a =
            (const kmrp_part *)kmrp_slab_ptr(&s->slab, s->parts[i]);
        if (!a)
            continue;
        for (j = i + 1u; j < s->part_len; j++) {
            const kmrp_part *b =
                (const kmrp_part *)kmrp_slab_ptr(&s->slab, s->parts[j]);
            if (b && a->id == b->id) {
                issues += 1u;
                note_err(rep, s, KMRP_ERR_VALIDATE, KMRP_TAG_PART, a->id, j,
                         "duplicate part id");
            }
        }
    }

    if (rep)
        rep->id_issues = issues;
    return issues ? KMRP_ERR_VALIDATE : KMRP_OK;
}

kmrp_status kmrp_validate_session_ex(kmrp_session *s, kmrp_validate_report *rep)
{
    kmrp_status st = KMRP_OK;
    kmrp_status first = KMRP_OK;
    kmrp_validate_report local;

    if (!s)
        return KMRP_ERR_STATE;
    if (!s->open)
        return KMRP_ERR_CLOSED;

    if (!rep) {
        kmrp_validate_report_clear(&local);
        rep = &local;
    } else {
        kmrp_validate_report_clear(rep);
    }

    st = kmrp_validate_section_agreements(s, rep);
    if (st != KMRP_OK && first == KMRP_OK)
        first = st;

    st = kmrp_validate_string_indices(s, rep);
    if (st != KMRP_OK && first == KMRP_OK)
        first = st;

    st = kmrp_validate_time_ordering(s, rep);
    if (st != KMRP_OK && first == KMRP_OK)
        first = st;

    st = kmrp_validate_severity_ranges(s, rep);
    if (st != KMRP_OK && first == KMRP_OK)
        first = st;

    st = kmrp_validate_id_uniqueness(s, rep);
    if (st != KMRP_OK && first == KMRP_OK)
        first = st;

    if (first == KMRP_OK) {
        s->validated = 1;
        return KMRP_OK;
    }

    s->validated = 0;
    if (s->opts.flags & KMRP_OPT_F_RECOVER_SOFT) {
        s->stats.validation_warnings += (uint64_t)rep->errors;
        s->validated = 1;
        return KMRP_OK;
    }
    return first;
}

kmrp_status kmrp_validate_session(kmrp_session *s)
{
    return kmrp_validate_session_ex(s, NULL);
}
