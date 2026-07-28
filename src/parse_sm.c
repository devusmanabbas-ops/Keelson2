#include "parse_sm.h"

#include "decoder.h"
#include "endian_codec.h"
#include "package_reader.h"
#include "section_dir.h"
#include "strtab.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

void kmrp_parse_sm_init(kmrp_parse_sm *sm)
{
    if (!sm)
        return;
    memset(sm, 0, sizeof(*sm));
    sm->phase = KMRP_PARSE_INIT;
    sm->status = KMRP_OK;
}

const char *kmrp_parse_phase_name(kmrp_parse_phase p)
{
    switch (p) {
    case KMRP_PARSE_INIT:      return "init";
    case KMRP_PARSE_HEADER:    return "header";
    case KMRP_PARSE_DIRECTORY: return "directory";
    case KMRP_PARSE_STRT:      return "strt";
    case KMRP_PARSE_IDENTITY:  return "identity";
    case KMRP_PARSE_TABLES:    return "tables";
    case KMRP_PARSE_XRIF:      return "xrif";
    case KMRP_PARSE_AUX:       return "aux";
    case KMRP_PARSE_FOOT:      return "foot";
    case KMRP_PARSE_DONE:      return "done";
    case KMRP_PARSE_ERROR:     return "error";
    default:                   return "unknown";
    }
}

static kmrp_status ensure_dir(kmrp_session *s)
{
    if (s->dir)
        return KMRP_OK;
    s->dir = (struct kmrp_section_dir *)calloc(1, sizeof(kmrp_section_dir));
    if (!s->dir) {
        kmrp_diag_set(&s->diag, KMRP_ERR_NOMEM, 0u, 0u, 0u,
                      "oom allocating section directory");
        return KMRP_ERR_NOMEM;
    }
    kmrp_section_dir_init(s->dir);
    return KMRP_OK;
}

static kmrp_status ensure_decoder(kmrp_session *s)
{
    size_t scratch;

    if (s->decoder)
        return KMRP_OK;

    scratch = s->opts.decoder_scratch ? s->opts.decoder_scratch : 4096u;
    s->decoder = kmrp_decoder_create(scratch);
    if (!s->decoder) {
        kmrp_diag_set(&s->diag, KMRP_ERR_NOMEM, 0u, 0u, 0u,
                      "oom allocating decoder");
        return KMRP_ERR_NOMEM;
    }
    return KMRP_OK;
}

static kmrp_status ensure_strtab(kmrp_session *s)
{
    if (s->strtab)
        return KMRP_OK;
    s->strtab = kmrp_strtab_create();
    if (!s->strtab) {
        kmrp_diag_set(&s->diag, KMRP_ERR_NOMEM, 0u, 0u, 0u,
                      "oom allocating strtab");
        return KMRP_ERR_NOMEM;
    }
    return KMRP_OK;
}

static kmrp_status section_blob(kmrp_session *s, uint32_t tag,
                                const uint8_t **blob_out, size_t *len_out,
                                uint32_t *rec_count_out)
{
    const kmrp_sect_ent *e;

    if (!s || !s->dir || !blob_out || !len_out)
        return KMRP_ERR_STATE;

    e = kmrp_section_dir_find(s->dir, tag);
    if (!e) {
        *blob_out = NULL;
        *len_out = 0;
        if (rec_count_out)
            *rec_count_out = 0;
        return KMRP_ERR_NOTFOUND;
    }
    if (!kmrp_section_dir_range_ok(e, s->package.len)) {
        kmrp_diag_set(&s->diag, KMRP_ERR_RANGE, tag, 0u, e->offset,
                      "section blob range invalid");
        return KMRP_ERR_RANGE;
    }

    *blob_out = s->package.data + e->offset;
    *len_out = e->length;
    if (rec_count_out)
        *rec_count_out = e->record_count;
    return KMRP_OK;
}

static kmrp_status decode_optional(kmrp_session *s, uint32_t tag)
{
    const uint8_t *blob;
    size_t len;
    uint32_t count;
    kmrp_status st;

    st = section_blob(s, tag, &blob, &len, &count);
    if (st == KMRP_ERR_NOTFOUND)
        return KMRP_OK;
    if (st != KMRP_OK)
        return st;

    if (s->opts.strict_crc) {
        st = kmrp_section_dir_verify_crc(s->dir, s->package.data,
                                         s->package.len, tag, &s->diag);
        if (st != KMRP_OK)
            return st;
    }

    kmrp_decoder_reset(s->decoder);
    kmrp_decoder_set_endian(s->decoder, s->dir->endian);
    st = kmrp_decoder_decode_section(s->decoder, s, tag, blob, len, count);
    if (st != KMRP_OK)
        return st;

    kmrp_session_emit(s, KMRP_EV_SECTION, tag, count);
    return KMRP_OK;
}

static kmrp_status phase_header(kmrp_session *s, kmrp_parse_sm *sm)
{
    kmrp_endian e;
    kmrp_file_header hdr;
    kmrp_status st;

    if (!s->package.data || s->package.len == 0u) {
        kmrp_diag_set(&s->diag, KMRP_ERR_STATE, 0u, 0u, 0u,
                      "parse_package requires loaded package buffer");
        sm->phase = KMRP_PARSE_ERROR;
        sm->status = KMRP_ERR_STATE;
        return KMRP_ERR_STATE;
    }

    st = kmrp_parse_header_bytes(s->package.data, s->package.len, &e, &hdr,
                                 &s->diag);
    if (st != KMRP_OK) {
        sm->phase = KMRP_PARSE_ERROR;
        sm->status = st;
        return st;
    }

    if (hdr.version == KMRP_VERSION_LEGACY) {
        if (!s->opts.allow_legacy) {
            kmrp_diag_set(&s->diag, KMRP_ERR_LEGACY, 0u, 0u, 4u,
                          "legacy package rejected");
            sm->phase = KMRP_PARSE_ERROR;
            sm->status = KMRP_ERR_LEGACY;
            return KMRP_ERR_LEGACY;
        }
        s->legacy = 1;
    }

    st = ensure_dir(s);
    if (st != KMRP_OK) {
        sm->phase = KMRP_PARSE_ERROR;
        sm->status = st;
        return st;
    }
    s->dir->endian = e;

    sm->last_tag = 0u;
    sm->phase = KMRP_PARSE_DIRECTORY;
    return KMRP_OK;
}

static kmrp_status phase_directory(kmrp_session *s, kmrp_parse_sm *sm)
{
    kmrp_endian e;
    kmrp_file_header hdr;
    kmrp_status st;

    st = ensure_dir(s);
    if (st != KMRP_OK)
        goto fail;

    st = kmrp_parse_header_bytes(s->package.data, s->package.len, &e, &hdr,
                                 &s->diag);
    if (st != KMRP_OK)
        goto fail;

    st = kmrp_section_dir_parse(s->dir, s->package.data, s->package.len, &hdr,
                                e, &s->diag);
    if (st != KMRP_OK)
        goto fail;

    if (s->opts.strict_crc) {
        st = kmrp_section_dir_verify_all_crc(s->dir, s->package.data,
                                             s->package.len, &s->diag);
        if (st != KMRP_OK)
            goto fail;
    }

    sm->sections_seen = s->dir->count;
    sm->phase = KMRP_PARSE_STRT;
    return KMRP_OK;

fail:
    sm->phase = KMRP_PARSE_ERROR;
    sm->status = st;
    return st;
}

static kmrp_status phase_strt(kmrp_session *s, kmrp_parse_sm *sm)
{
    const uint8_t *blob;
    size_t len;
    uint32_t count;
    kmrp_status st;

    st = ensure_strtab(s);
    if (st != KMRP_OK)
        goto fail;

    st = section_blob(s, KMRP_TAG_STRT, &blob, &len, &count);
    if (st != KMRP_OK)
        goto fail;

    if (s->opts.strict_crc) {
        st = kmrp_section_dir_verify_crc(s->dir, s->package.data,
                                         s->package.len, KMRP_TAG_STRT,
                                         &s->diag);
        if (st != KMRP_OK)
            goto fail;
    }

    st = kmrp_strtab_decode(s->strtab, s, blob, len, s->dir->endian);
    if (st != KMRP_OK)
        goto fail;

    st = kmrp_strtab_resolve_session(s->strtab, s);
    if (st != KMRP_OK)
        goto fail;

    sm->last_tag = KMRP_TAG_STRT;
    kmrp_session_emit(s, KMRP_EV_SECTION, KMRP_TAG_STRT,
                      kmrp_strtab_count(s->strtab));
    sm->phase = KMRP_PARSE_IDENTITY;
    return KMRP_OK;

fail:
    sm->phase = KMRP_PARSE_ERROR;
    sm->status = st;
    return st;
}

static kmrp_status phase_identity(kmrp_session *s, kmrp_parse_sm *sm)
{
    kmrp_status st;

    st = ensure_decoder(s);
    if (st != KMRP_OK)
        goto fail;

    kmrp_decoder_set_endian(s->decoder, s->dir->endian);

    st = decode_optional(s, KMRP_TAG_ACFT);
    if (st != KMRP_OK)
        goto fail;
    sm->last_tag = KMRP_TAG_ACFT;

    st = decode_optional(s, KMRP_TAG_META);
    if (st != KMRP_OK)
        goto fail;
    sm->last_tag = KMRP_TAG_META;

    sm->phase = KMRP_PARSE_TABLES;
    return KMRP_OK;

fail:
    sm->phase = KMRP_PARSE_ERROR;
    sm->status = st;
    return st;
}

static kmrp_status phase_tables(kmrp_session *s, kmrp_parse_sm *sm)
{
    static const uint32_t tags[] = {
        KMRP_TAG_WLOG, KMRP_TAG_FCOD, KMRP_TAG_PART
    };
    size_t i;
    kmrp_status st;

    st = ensure_decoder(s);
    if (st != KMRP_OK)
        goto fail;

    for (i = 0; i < sizeof(tags) / sizeof(tags[0]); i++) {
        st = decode_optional(s, tags[i]);
        if (st != KMRP_OK)
            goto fail;
        sm->last_tag = tags[i];
    }

    sm->phase = KMRP_PARSE_XRIF;
    return KMRP_OK;

fail:
    sm->phase = KMRP_PARSE_ERROR;
    sm->status = st;
    return st;
}

static kmrp_status phase_xrif(kmrp_session *s, kmrp_parse_sm *sm)
{
    kmrp_status st = decode_optional(s, KMRP_TAG_XRIF);
    if (st != KMRP_OK) {
        sm->phase = KMRP_PARSE_ERROR;
        sm->status = st;
        return st;
    }
    sm->last_tag = KMRP_TAG_XRIF;
    sm->phase = KMRP_PARSE_AUX;
    return KMRP_OK;
}

static kmrp_status phase_aux(kmrp_session *s, kmrp_parse_sm *sm)
{
    static const uint32_t tags[] = {
        KMRP_TAG_SENS, KMRP_TAG_EXTN, KMRP_TAG_IDX1
    };
    size_t i;
    kmrp_status st;

    for (i = 0; i < sizeof(tags) / sizeof(tags[0]); i++) {
        if (tags[i] == KMRP_TAG_SENS &&
            (s->opts.flags & KMRP_OPT_F_LAZY_SENSORS)) {
            /* Defer sensor payload decode; still acknowledge presence. */
            if (kmrp_section_dir_has(s->dir, KMRP_TAG_SENS))
                kmrp_session_emit(s, KMRP_EV_SECTION, KMRP_TAG_SENS, 0u);
            continue;
        }
        st = decode_optional(s, tags[i]);
        if (st != KMRP_OK) {
            sm->phase = KMRP_PARSE_ERROR;
            sm->status = st;
            return st;
        }
        sm->last_tag = tags[i];
    }

    sm->phase = KMRP_PARSE_FOOT;
    return KMRP_OK;
}

static kmrp_status phase_foot(kmrp_session *s, kmrp_parse_sm *sm)
{
    kmrp_footer foot;
    kmrp_file_header hdr;
    kmrp_endian e;
    kmrp_status st;

    st = kmrp_parse_header_bytes(s->package.data, s->package.len, &e, &hdr,
                                 &s->diag);
    if (st != KMRP_OK)
        goto fail;

    st = kmrp_parse_footer_bytes(s->package.data, s->package.len, e, &hdr,
                                 &foot, &s->diag);
    if (st != KMRP_OK)
        goto fail;

    st = kmrp_verify_package_crc(s->package.data, s->package.len, &hdr, &foot,
                                 s->opts.strict_crc, &s->diag);
    if (st != KMRP_OK)
        goto fail;

    sm->last_tag = KMRP_TAG_FOOT;
    kmrp_session_emit(s, KMRP_EV_SECTION, KMRP_TAG_FOOT, 1u);
    sm->phase = KMRP_PARSE_DONE;
    sm->status = KMRP_OK;
    return KMRP_OK;

fail:
    sm->phase = KMRP_PARSE_ERROR;
    sm->status = st;
    return st;
}

kmrp_status kmrp_parse_run_phase(kmrp_session *s, kmrp_parse_sm *sm,
                                 kmrp_parse_phase phase)
{
    if (!s || !sm)
        return KMRP_ERR_STATE;

    switch (phase) {
    case KMRP_PARSE_HEADER:    return phase_header(s, sm);
    case KMRP_PARSE_DIRECTORY: return phase_directory(s, sm);
    case KMRP_PARSE_STRT:      return phase_strt(s, sm);
    case KMRP_PARSE_IDENTITY:  return phase_identity(s, sm);
    case KMRP_PARSE_TABLES:    return phase_tables(s, sm);
    case KMRP_PARSE_XRIF:      return phase_xrif(s, sm);
    case KMRP_PARSE_AUX:       return phase_aux(s, sm);
    case KMRP_PARSE_FOOT:      return phase_foot(s, sm);
    default:
        kmrp_diag_set(&s->diag, KMRP_ERR_STATE, 0u, 0u, 0u,
                      "cannot run phase %s", kmrp_parse_phase_name(phase));
        return KMRP_ERR_STATE;
    }
}

kmrp_status kmrp_parse_package(kmrp_session *s)
{
    kmrp_parse_sm sm;
    kmrp_status st;

    if (!s)
        return KMRP_ERR_STATE;

    kmrp_diag_clear(&s->diag);
    kmrp_parse_sm_init(&sm);

    sm.phase = KMRP_PARSE_HEADER;
    st = phase_header(s, &sm);
    if (st != KMRP_OK)
        return st;

    st = phase_directory(s, &sm);
    if (st != KMRP_OK)
        return st;

    st = phase_strt(s, &sm);
    if (st != KMRP_OK)
        return st;

    st = phase_identity(s, &sm);
    if (st != KMRP_OK)
        return st;

    st = phase_tables(s, &sm);
    if (st != KMRP_OK)
        return st;

    st = phase_xrif(s, &sm);
    if (st != KMRP_OK)
        return st;

    st = phase_aux(s, &sm);
    if (st != KMRP_OK)
        return st;

    st = phase_foot(s, &sm);
    if (st != KMRP_OK)
        return st;

    s->open = 1;
    kmrp_session_emit(s, KMRP_EV_OPEN, (uint32_t)s->package.len,
                      sm.sections_seen);
    return KMRP_OK;
}
