#include "decoder.h"

#include "endian_codec.h"
#include "legacy.h"
#include "slab.h"
#include "util.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Sensor records stored as hdr followed by sample bytes in one slab block. */

kmrp_decoder *kmrp_decoder_create(size_t scratch_cap)
{
    kmrp_decoder *d = (kmrp_decoder *)calloc(1, sizeof(*d));
    if (!d)
        return NULL;
    d->state = KMRP_DEC_IDLE;
    d->endian = KMRP_ENDIAN_LE;
    if (scratch_cap < 256u)
        scratch_cap = 256u;
    d->scratch = (uint8_t *)malloc(scratch_cap);
    if (!d->scratch) {
        free(d);
        return NULL;
    }
    d->scratch_cap = scratch_cap;
    d->scratch_used = 0;
    return d;
}

void kmrp_decoder_destroy(kmrp_decoder *d)
{
    if (!d)
        return;
    free(d->scratch);
    free(d);
}

void kmrp_decoder_reset(kmrp_decoder *d)
{
    if (!d)
        return;
    d->state = KMRP_DEC_IDLE;
    d->section_tag = 0u;
    d->expected_count = 0u;
    d->decoded_count = 0u;
    d->cursor = 0u;
    d->blob_len = 0u;
    d->scratch_used = 0u;
    d->last_error = KMRP_OK;
    /* scratch allocation and capacity retained for reuse */
}

void kmrp_decoder_set_endian(kmrp_decoder *d, kmrp_endian e)
{
    if (!d)
        return;
    d->endian = e;
}

kmrp_status kmrp_decoder_ensure_scratch(kmrp_decoder *d, size_t need)
{
    uint8_t *nb;
    size_t ncap;

    if (!d)
        return KMRP_ERR_STATE;
    if (need <= d->scratch_cap)
        return KMRP_OK;

    ncap = d->scratch_cap ? d->scratch_cap : 256u;
    while (ncap < need) {
        if (ncap > (SIZE_MAX / 2u))
            return KMRP_ERR_FULL;
        ncap *= 2u;
    }
    nb = (uint8_t *)realloc(d->scratch, ncap);
    if (!nb)
        return KMRP_ERR_NOMEM;
    d->scratch = nb;
    d->scratch_cap = ncap;
    return KMRP_OK;
}

kmrp_status kmrp_decoder_begin(kmrp_decoder *d, uint32_t tag,
                               uint32_t record_count, size_t blob_len)
{
    if (!d)
        return KMRP_ERR_STATE;
    if (d->state != KMRP_DEC_IDLE && d->state != KMRP_DEC_DONE &&
        d->state != KMRP_DEC_ERROR) {
        d->last_error = KMRP_ERR_STATE;
        d->state = KMRP_DEC_ERROR;
        return KMRP_ERR_STATE;
    }

    d->section_tag = tag;
    d->expected_count = record_count;
    d->decoded_count = 0u;
    d->cursor = 0u;
    d->blob_len = (uint32_t)((blob_len > 0xffffffffu) ? 0xffffffffu : blob_len);
    d->scratch_used = 0u;
    d->last_error = KMRP_OK;
    d->state = KMRP_DEC_HEADER;
    return KMRP_OK;
}

kmrp_status kmrp_decoder_finish(kmrp_decoder *d, kmrp_diag *diag)
{
    if (!d)
        return KMRP_ERR_STATE;
    if (d->state == KMRP_DEC_ERROR)
        return d->last_error != KMRP_OK ? d->last_error : KMRP_ERR_INTERNAL;

    if (d->expected_count != 0u && d->decoded_count != d->expected_count) {
        kmrp_diag_set(diag, KMRP_ERR_FORMAT, d->section_tag, d->decoded_count,
                      d->cursor,
                      "decoded %u records but directory expected %u",
                      d->decoded_count, d->expected_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_FORMAT;
        return KMRP_ERR_FORMAT;
    }

    d->state = KMRP_DEC_DONE;
    return KMRP_OK;
}

kmrp_decoder_state kmrp_decoder_get_state(const kmrp_decoder *d)
{
    return d ? d->state : KMRP_DEC_ERROR;
}

uint32_t kmrp_decoder_decoded(const kmrp_decoder *d)
{
    return d ? d->decoded_count : 0u;
}

static kmrp_status push_fixed(kmrp_decoder *d, kmrp_session *s,
                              kmrp_rec_kind kind, uint32_t id,
                              const void *rec, size_t rec_size,
                              kmrp_handle **arr, uint32_t *len, uint32_t *cap)
{
    kmrp_handle h;
    kmrp_status st;

    st = kmrp_slab_alloc_copy(&s->slab, (uint32_t)kind, id, rec, rec_size, &h);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, d->section_tag, id, d->cursor,
                      "slab copy failed for kind %u id %u", (unsigned)kind, id);
        d->state = KMRP_DEC_ERROR;
        d->last_error = st;
        return st;
    }
    kmrp_session_note_slab_activity(s);

    st = kmrp_session_push_handle(arr, len, cap, h);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, d->section_tag, id, d->cursor,
                      "handle table full for kind %u", (unsigned)kind);
        d->state = KMRP_DEC_ERROR;
        d->last_error = st;
        return st;
    }

    d->decoded_count += 1u;
    s->stats.records_decoded += 1u;
    return KMRP_OK;
}

kmrp_status kmrp_decoder_wlog(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len,
                              uint32_t record_count)
{
    uint32_t i;
    kmrp_status st;
    size_t wire = KMRP_WIRE_WORKLOG;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_WLOG, record_count, len);
    if (st != KMRP_OK)
        return st;

    d->state = KMRP_DEC_RECORDS;

    if (record_count == 0u && len >= KMRP_WIRE_WORKLOG)
        record_count = (uint32_t)(len / KMRP_WIRE_WORKLOG);
    else if (record_count == 0u && len >= 40u)
        record_count = (uint32_t)(len / 40u);
    d->expected_count = record_count;

    if (record_count > 0u &&
        (size_t)record_count * KMRP_WIRE_WORKLOG <= len) {
        wire = KMRP_WIRE_WORKLOG;
    } else if (record_count > 0u && (size_t)record_count * 40u <= len) {
        wire = 40u;
        s->legacy = 1;
    } else {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_WLOG, 0u, 0u,
                      "WLOG needs %zu bytes for %u records, have %zu",
                      (size_t)record_count * KMRP_WIRE_WORKLOG, record_count,
                      len);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_RANGE;
        return KMRP_ERR_RANGE;
    }
    if (record_count > KMRP_MAX_WORKLOG) {
        kmrp_diag_set(&s->diag, KMRP_ERR_FULL, KMRP_TAG_WLOG, 0u, 0u,
                      "WLOG count %u exceeds max", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_FULL;
        return KMRP_ERR_FULL;
    }

    st = kmrp_decoder_ensure_scratch(d, KMRP_WIRE_WORKLOG);
    if (st != KMRP_OK)
        return st;

    for (i = 0; i < record_count; i++) {
        kmrp_worklog wl;
        const uint8_t *row = blob + (size_t)i * wire;
        d->cursor = (uint32_t)((size_t)i * wire);

        if (wire == KMRP_WIRE_WORKLOG)
            st = kmrp_decode_worklog(d->endian, row, KMRP_WIRE_WORKLOG, &wl);
        else
            st = kmrp_legacy_decode_worklog_v1(d->endian, row, wire, &wl);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_WLOG, i, d->cursor,
                          "worklog decode failed at %u", i);
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }

        /* Prefer on-wire id; fall back to ordinal if zeroed legacy rows. */
        if (wl.id == 0u)
            wl.id = i + 1u;

        st = push_fixed(d, s, KMRP_REC_WORKLOG, wl.id, &wl, sizeof(wl),
                        &s->worklogs, &s->worklog_len, &s->worklog_cap);
        if (st != KMRP_OK)
            return st;
    }

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_fcod(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len,
                              uint32_t record_count)
{
    uint32_t i;
    kmrp_status st;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_FCOD, record_count, len);
    if (st != KMRP_OK)
        return st;
    d->state = KMRP_DEC_RECORDS;

    if (record_count == 0u && len >= KMRP_WIRE_FAULT)
        record_count = (uint32_t)(len / KMRP_WIRE_FAULT);
    d->expected_count = record_count;

    if ((size_t)record_count * KMRP_WIRE_FAULT > len) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_FCOD, 0u, 0u,
                      "FCOD truncated for %u records", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_RANGE;
        return KMRP_ERR_RANGE;
    }
    if (record_count > KMRP_MAX_FAULTS) {
        kmrp_diag_set(&s->diag, KMRP_ERR_FULL, KMRP_TAG_FCOD, 0u, 0u,
                      "FCOD count %u exceeds max", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_FULL;
        return KMRP_ERR_FULL;
    }

    for (i = 0; i < record_count; i++) {
        kmrp_fault f;
        const uint8_t *row = blob + (size_t)i * KMRP_WIRE_FAULT;
        d->cursor = (uint32_t)((size_t)i * KMRP_WIRE_FAULT);

        st = kmrp_decode_fault(d->endian, row, KMRP_WIRE_FAULT, &f);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_FCOD, i, d->cursor,
                          "fault decode failed at %u", i);
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }
        if (f.id == 0u)
            f.id = i + 1u;

        st = push_fixed(d, s, KMRP_REC_FAULT, f.id, &f, sizeof(f),
                        &s->faults, &s->fault_len, &s->fault_cap);
        if (st != KMRP_OK)
            return st;
    }

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_part(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len,
                              uint32_t record_count)
{
    uint32_t i;
    kmrp_status st;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_PART, record_count, len);
    if (st != KMRP_OK)
        return st;
    d->state = KMRP_DEC_RECORDS;

    if (record_count == 0u && len >= KMRP_WIRE_PART)
        record_count = (uint32_t)(len / KMRP_WIRE_PART);
    d->expected_count = record_count;

    if ((size_t)record_count * KMRP_WIRE_PART > len) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_PART, 0u, 0u,
                      "PART truncated for %u records", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_RANGE;
        return KMRP_ERR_RANGE;
    }
    if (record_count > KMRP_MAX_PARTS) {
        kmrp_diag_set(&s->diag, KMRP_ERR_FULL, KMRP_TAG_PART, 0u, 0u,
                      "PART count %u exceeds max", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_FULL;
        return KMRP_ERR_FULL;
    }

    for (i = 0; i < record_count; i++) {
        kmrp_part p;
        const uint8_t *row = blob + (size_t)i * KMRP_WIRE_PART;
        d->cursor = (uint32_t)((size_t)i * KMRP_WIRE_PART);

        st = kmrp_decode_part(d->endian, row, KMRP_WIRE_PART, &p);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_PART, i, d->cursor,
                          "part decode failed at %u", i);
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }
        if (p.id == 0u)
            p.id = i + 1u;

        st = push_fixed(d, s, KMRP_REC_PART, p.id, &p, sizeof(p),
                        &s->parts, &s->part_len, &s->part_cap);
        if (st != KMRP_OK)
            return st;
    }

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_xrif(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len,
                              uint32_t record_count)
{
    uint32_t i;
    kmrp_status st;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_XRIF, record_count, len);
    if (st != KMRP_OK)
        return st;
    d->state = KMRP_DEC_RECORDS;

    if (record_count == 0u && len >= KMRP_WIRE_XREF)
        record_count = (uint32_t)(len / KMRP_WIRE_XREF);
    d->expected_count = record_count;

    if ((size_t)record_count * KMRP_WIRE_XREF > len) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_XRIF, 0u, 0u,
                      "XRIF truncated for %u records", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_RANGE;
        return KMRP_ERR_RANGE;
    }
    if (record_count > KMRP_MAX_XREFS) {
        kmrp_diag_set(&s->diag, KMRP_ERR_FULL, KMRP_TAG_XRIF, 0u, 0u,
                      "XRIF count %u exceeds max", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_FULL;
        return KMRP_ERR_FULL;
    }

    for (i = 0; i < record_count; i++) {
        kmrp_xref x;
        const uint8_t *row = blob + (size_t)i * KMRP_WIRE_XREF;
        d->cursor = (uint32_t)((size_t)i * KMRP_WIRE_XREF);

        st = kmrp_decode_xref(d->endian, row, KMRP_WIRE_XREF, &x);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_XRIF, i, d->cursor,
                          "xref decode failed at %u", i);
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }
        if (x.id == 0u)
            x.id = i + 1u;

        switch (x.kind) {
        case KMRP_XREF_WORK_FAULT:
        case KMRP_XREF_WORK_PART:
        case KMRP_XREF_FAULT_PART:
        case KMRP_XREF_SENSOR_WORK:
        case KMRP_XREF_EXT_LINK:
            break;
        default:
            kmrp_diag_set(&s->diag, KMRP_ERR_XREF, KMRP_TAG_XRIF, x.id,
                          d->cursor, "unknown xref kind %u", x.kind);
            d->state = KMRP_DEC_ERROR;
            d->last_error = KMRP_ERR_XREF;
            return KMRP_ERR_XREF;
        }

        st = push_fixed(d, s, KMRP_REC_XREF, x.id, &x, sizeof(x),
                        &s->xrefs, &s->xref_len, &s->xref_cap);
        if (st != KMRP_OK)
            return st;
    }

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_sens(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len,
                              uint32_t record_count)
{
    size_t off = 0u;
    uint32_t i;
    kmrp_status st;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_SENS, record_count, len);
    if (st != KMRP_OK)
        return st;
    d->state = KMRP_DEC_RECORDS;

    if (record_count > KMRP_MAX_SENSORS) {
        kmrp_diag_set(&s->diag, KMRP_ERR_FULL, KMRP_TAG_SENS, 0u, 0u,
                      "SENS count %u exceeds max", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_FULL;
        return KMRP_ERR_FULL;
    }

    /*
     * When directory record_count is zero, walk until blob exhausted.
     * Each record is sensor_hdr followed by sample_bytes of payload.
     */
    i = 0u;
    while (off < len) {
        kmrp_sensor_hdr hdr;
        size_t total;
        kmrp_handle h;

        if (record_count != 0u && i >= record_count)
            break;

        if (off + KMRP_WIRE_SENSOR_HDR > len) {
            kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_SENS, i,
                          (uint32_t)off, "truncated sensor header at %u", i);
            d->state = KMRP_DEC_ERROR;
            d->last_error = KMRP_ERR_RANGE;
            return KMRP_ERR_RANGE;
        }

        d->cursor = (uint32_t)off;
        st = kmrp_decode_sensor_hdr(d->endian, blob + off, KMRP_WIRE_SENSOR_HDR,
                                    &hdr);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_SENS, i, d->cursor,
                          "sensor hdr decode failed");
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }
        off += KMRP_WIRE_SENSOR_HDR;

        if (hdr.sample_bytes > KMRP_MAX_SAMPLE_BYTES) {
            kmrp_diag_set(&s->diag, KMRP_ERR_FULL, KMRP_TAG_SENS, hdr.id,
                          d->cursor, "sample_bytes %u exceeds max",
                          hdr.sample_bytes);
            d->state = KMRP_DEC_ERROR;
            d->last_error = KMRP_ERR_FULL;
            return KMRP_ERR_FULL;
        }
        if (off + hdr.sample_bytes > len) {
            kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_SENS, hdr.id,
                          (uint32_t)off, "sample payload truncated");
            d->state = KMRP_DEC_ERROR;
            d->last_error = KMRP_ERR_RANGE;
            return KMRP_ERR_RANGE;
        }

        if (hdr.sample_format != 1u && hdr.sample_format != 2u &&
            hdr.sample_format != 3u) {
            kmrp_diag_set(&s->diag, KMRP_ERR_FORMAT, KMRP_TAG_SENS, hdr.id,
                          d->cursor, "unsupported sample_format %u",
                          hdr.sample_format);
            d->state = KMRP_DEC_ERROR;
            d->last_error = KMRP_ERR_FORMAT;
            return KMRP_ERR_FORMAT;
        }

        total = sizeof(kmrp_sensor_hdr) + (size_t)hdr.sample_bytes;
        st = kmrp_decoder_ensure_scratch(d, total);
        if (st != KMRP_OK) {
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }

        memcpy(d->scratch, &hdr, sizeof(hdr));
        if (hdr.sample_bytes > 0u)
            memcpy(d->scratch + sizeof(hdr), blob + off, hdr.sample_bytes);
        d->scratch_used = total;
        off += hdr.sample_bytes;

        if (hdr.id == 0u)
            hdr.id = i + 1u;
        /* Re-stamp id into scratch copy after possible assignment. */
        memcpy(d->scratch, &hdr, sizeof(hdr));

        st = kmrp_slab_alloc_copy(&s->slab, KMRP_REC_SENSOR, hdr.id,
                                  d->scratch, total, &h);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_SENS, hdr.id, d->cursor,
                          "sensor slab copy failed");
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }
        kmrp_session_note_slab_activity(s);

        st = kmrp_session_push_handle(&s->sensors, &s->sensor_len,
                                      &s->sensor_cap, h);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_SENS, hdr.id, d->cursor,
                          "sensor handle table full");
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }

        d->decoded_count += 1u;
        s->stats.records_decoded += 1u;
        i++;

        if (record_count == 0u && i >= KMRP_MAX_SENSORS) {
            kmrp_diag_set(&s->diag, KMRP_ERR_FULL, KMRP_TAG_SENS, 0u,
                          (uint32_t)off, "implicit sensor walk hit max");
            d->state = KMRP_DEC_ERROR;
            d->last_error = KMRP_ERR_FULL;
            return KMRP_ERR_FULL;
        }
    }

    if (record_count == 0u)
        d->expected_count = d->decoded_count;

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_acft(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len)
{
    kmrp_aircraft ac;
    kmrp_handle h;
    kmrp_status st;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_ACFT, 1u, len);
    if (st != KMRP_OK)
        return st;
    d->state = KMRP_DEC_RECORDS;

    if (len < KMRP_WIRE_AIRCRAFT) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_ACFT, 0u, 0u,
                      "ACFT section too short (%zu)", len);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_RANGE;
        return KMRP_ERR_RANGE;
    }

    st = kmrp_decode_aircraft(d->endian, blob, KMRP_WIRE_AIRCRAFT, &ac);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, KMRP_TAG_ACFT, 0u, 0u,
                      "aircraft decode failed");
        d->state = KMRP_DEC_ERROR;
        d->last_error = st;
        return st;
    }

    st = kmrp_slab_alloc_copy(&s->slab, KMRP_REC_AIRCRAFT, 1u, &ac, sizeof(ac),
                              &h);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, KMRP_TAG_ACFT, 0u, 0u,
                      "aircraft slab copy failed");
        d->state = KMRP_DEC_ERROR;
        d->last_error = st;
        return st;
    }
    kmrp_session_note_slab_activity(s);
    s->aircraft = h;
    d->decoded_count = 1u;
    s->stats.records_decoded += 1u;

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_meta(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len)
{
    kmrp_meta meta;
    kmrp_handle h;
    kmrp_status st;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_META, 1u, len);
    if (st != KMRP_OK)
        return st;
    d->state = KMRP_DEC_RECORDS;

    if (len < KMRP_WIRE_META) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_META, 0u, 0u,
                      "META section too short (%zu)", len);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_RANGE;
        return KMRP_ERR_RANGE;
    }

    st = kmrp_decode_meta(d->endian, blob, KMRP_WIRE_META, &meta);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, KMRP_TAG_META, 0u, 0u,
                      "meta decode failed");
        d->state = KMRP_DEC_ERROR;
        d->last_error = st;
        return st;
    }

    st = kmrp_slab_alloc_copy(&s->slab, KMRP_REC_META, 1u, &meta, sizeof(meta),
                              &h);
    if (st != KMRP_OK) {
        kmrp_diag_set(&s->diag, st, KMRP_TAG_META, 0u, 0u,
                      "meta slab copy failed");
        d->state = KMRP_DEC_ERROR;
        d->last_error = st;
        return st;
    }
    kmrp_session_note_slab_activity(s);
    s->meta = h;
    d->decoded_count = 1u;
    s->stats.records_decoded += 1u;

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_extn(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len,
                              uint32_t record_count)
{
    uint32_t i;
    kmrp_status st;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_EXTN, record_count, len);
    if (st != KMRP_OK)
        return st;
    d->state = KMRP_DEC_RECORDS;

    if (record_count == 0u && len >= KMRP_WIRE_EXT)
        record_count = (uint32_t)(len / KMRP_WIRE_EXT);
    d->expected_count = record_count;

    if ((size_t)record_count * KMRP_WIRE_EXT > len) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_EXTN, 0u, 0u,
                      "EXTN truncated for %u records", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_RANGE;
        return KMRP_ERR_RANGE;
    }

    for (i = 0; i < record_count; i++) {
        kmrp_ext_rec er;
        const uint8_t *row = blob + (size_t)i * KMRP_WIRE_EXT;
        d->cursor = (uint32_t)((size_t)i * KMRP_WIRE_EXT);

        st = kmrp_decode_ext_rec(d->endian, row, KMRP_WIRE_EXT, &er);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_EXTN, i, d->cursor,
                          "ext decode failed at %u", i);
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }
        if (er.id == 0u)
            er.id = i + 1u;

        /* Payload offsets are relative to package start when non-zero. */
        if (er.payload_len > 0u) {
            uint32_t end;
            if (kmrp_overflow_add_u32(er.payload_off, er.payload_len, &end) ||
                (size_t)end > s->package.len) {
                kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_EXTN, er.id,
                              d->cursor, "ext payload range invalid");
                d->state = KMRP_DEC_ERROR;
                d->last_error = KMRP_ERR_RANGE;
                return KMRP_ERR_RANGE;
            }
        }

        st = push_fixed(d, s, KMRP_REC_EXT, er.id, &er, sizeof(er),
                        &s->exts, &s->ext_len, &s->ext_cap);
        if (st != KMRP_OK)
            return st;
    }

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_idx1(kmrp_decoder *d, kmrp_session *s,
                              const uint8_t *blob, size_t len,
                              uint32_t record_count)
{
    uint32_t i;
    kmrp_status st;

    if (!d || !s || !blob)
        return KMRP_ERR_STATE;

    st = kmrp_decoder_begin(d, KMRP_TAG_IDX1, record_count, len);
    if (st != KMRP_OK)
        return st;
    d->state = KMRP_DEC_RECORDS;

    if (record_count == 0u && len >= KMRP_WIRE_INDEX)
        record_count = (uint32_t)(len / KMRP_WIRE_INDEX);
    d->expected_count = record_count;

    if ((size_t)record_count * KMRP_WIRE_INDEX > len) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, KMRP_TAG_IDX1, 0u, 0u,
                      "IDX1 truncated for %u records", record_count);
        d->state = KMRP_DEC_ERROR;
        d->last_error = KMRP_ERR_RANGE;
        return KMRP_ERR_RANGE;
    }

    /*
     * Index entries are validated and counted; durable storage lives in the
     * derived index module. We still copy each entry into the slab so that
     * generation-tied views can bind them during validation passes.
     */
    for (i = 0; i < record_count; i++) {
        kmrp_index_ent ie;
        kmrp_handle h;
        const uint8_t *row = blob + (size_t)i * KMRP_WIRE_INDEX;
        d->cursor = (uint32_t)((size_t)i * KMRP_WIRE_INDEX);

        st = kmrp_decode_index_ent(d->endian, row, KMRP_WIRE_INDEX, &ie);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_IDX1, i, d->cursor,
                          "index entry decode failed at %u", i);
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }

        if (!kmrp_tag_is_known(ie.section_tag) && ie.section_tag != 0u) {
            kmrp_diag_set(&s->diag, KMRP_ERR_FORMAT, KMRP_TAG_IDX1, ie.id,
                          d->cursor, "index entry references unknown tag");
            d->state = KMRP_DEC_ERROR;
            d->last_error = KMRP_ERR_FORMAT;
            return KMRP_ERR_FORMAT;
        }

        st = kmrp_slab_alloc_copy(&s->slab, KMRP_REC_INDEX, ie.id ? ie.id : i,
                                  &ie, sizeof(ie), &h);
        if (st != KMRP_OK) {
            kmrp_diag_set(&s->diag, st, KMRP_TAG_IDX1, ie.id, d->cursor,
                          "index slab copy failed");
            d->state = KMRP_DEC_ERROR;
            d->last_error = st;
            return st;
        }
        kmrp_session_note_slab_activity(s);
        (void)h;
        d->decoded_count += 1u;
        s->stats.records_decoded += 1u;
    }

    return kmrp_decoder_finish(d, &s->diag);
}

kmrp_status kmrp_decoder_decode_section(kmrp_decoder *d, kmrp_session *s,
                                        uint32_t tag, const uint8_t *blob,
                                        size_t len, uint32_t record_count)
{
    if (!d || !s)
        return KMRP_ERR_STATE;

    kmrp_decoder_reset(d);

    switch (tag) {
    case KMRP_TAG_WLOG:
        return kmrp_decoder_wlog(d, s, blob, len, record_count);
    case KMRP_TAG_FCOD:
        return kmrp_decoder_fcod(d, s, blob, len, record_count);
    case KMRP_TAG_PART:
        return kmrp_decoder_part(d, s, blob, len, record_count);
    case KMRP_TAG_XRIF:
        return kmrp_decoder_xrif(d, s, blob, len, record_count);
    case KMRP_TAG_SENS:
        return kmrp_decoder_sens(d, s, blob, len, record_count);
    case KMRP_TAG_ACFT:
        return kmrp_decoder_acft(d, s, blob, len);
    case KMRP_TAG_META:
        return kmrp_decoder_meta(d, s, blob, len);
    case KMRP_TAG_EXTN:
        return kmrp_decoder_extn(d, s, blob, len, record_count);
    case KMRP_TAG_IDX1:
        return kmrp_decoder_idx1(d, s, blob, len, record_count);
    case KMRP_TAG_STRT:
    case KMRP_TAG_FOOT:
        kmrp_diag_set(&s->diag, KMRP_ERR_STATE, tag, 0u, 0u,
                      "section 0x%08x handled outside decoder", tag);
        return KMRP_ERR_STATE;
    default:
        kmrp_diag_set(&s->diag, KMRP_ERR_SECTION, tag, 0u, 0u,
                      "no decoder for tag 0x%08x", tag);
        return KMRP_ERR_SECTION;
    }
}
