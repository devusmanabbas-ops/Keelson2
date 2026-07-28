#include "session.h"

#include "checkpoint.h"
#include "cursor.h"
#include "decoder.h"
#include "derived_index.h"
#include "export.h"
#include "legacy.h"
#include "observer.h"
#include "package_reader.h"
#include "page_cache.h"
#include "parse_sm.h"
#include "rec_cache.h"
#include "recover.h"
#include "section_dir.h"
#include "slab.h"
#include "strtab.h"
#include "util.h"
#include "validate.h"
#include "xref_resolve.h"

#include <stdlib.h>
#include <string.h>

static const char *KEELSON_VERSION = "1.4.2";

void kmrp_session_emit(kmrp_session *s, kmrp_event ev, uint32_t a, uint32_t b)
{
    if (!s || !s->observer)
        return;
    s->observer(ev, a, b, s->observer_user);
}

kmrp_status kmrp_session_push_handle(kmrp_handle **arr, uint32_t *len,
                                     uint32_t *cap, kmrp_handle h)
{
    kmrp_handle *n;
    uint32_t ncap;

    if (!arr || !len || !cap)
        return KMRP_ERR_STATE;
    if (*len < *cap) {
        (*arr)[(*len)++] = h;
        return KMRP_OK;
    }
    ncap = *cap ? (*cap * 2u) : 8u;
    if (ncap < *len + 1u)
        ncap = *len + 1u;
    n = (kmrp_handle *)realloc(*arr, (size_t)ncap * sizeof(kmrp_handle));
    if (!n)
        return KMRP_ERR_NOMEM;
    *arr = n;
    *cap = ncap;
    (*arr)[(*len)++] = h;
    return KMRP_OK;
}

/*
 * Called after slab allocations that may have relocated storage.
 *
 * Page cache is told about the new generation so pin/get drop stale windows.
 * Session epoch is intentionally NOT bumped here: epoch tracks open/reopen/
 * reset boundaries. Hot record-cache entries are keyed to epoch for the
 * export fast path; keeping epoch stable across growth preserves hot hits
 * for exporters that warmed the cache earlier in the same open.
 */
void kmrp_session_note_slab_activity(kmrp_session *s)
{
    uint32_t grows;
    uint32_t gen;

    if (!s)
        return;

    grows = kmrp_slab_grow_count(&s->slab);
    s->stats.slab_bytes = (uint64_t)kmrp_slab_capacity(&s->slab);
    if (grows == (uint32_t)s->stats.slab_grows)
        return;

    s->stats.slab_grows = grows;
    gen = kmrp_slab_generation(&s->slab);

    if (s->pages)
        kmrp_page_cache_note_generation(s->pages, s->epoch, gen);

    kmrp_session_emit(s, KMRP_EV_SLAB_GROW, gen, grows);
}

static void session_clear_handles(kmrp_session *s)
{
    if (!s)
        return;
    free(s->worklogs);
    free(s->faults);
    free(s->parts);
    free(s->xrefs);
    free(s->sensors);
    free(s->exts);
    s->worklogs = NULL;
    s->faults = NULL;
    s->parts = NULL;
    s->xrefs = NULL;
    s->sensors = NULL;
    s->exts = NULL;
    s->worklog_len = s->worklog_cap = 0;
    s->fault_len = s->fault_cap = 0;
    s->part_len = s->part_cap = 0;
    s->xref_len = s->xref_cap = 0;
    s->sensor_len = s->sensor_cap = 0;
    s->ext_len = s->ext_cap = 0;
    s->aircraft = KMRP_HANDLE_NONE;
    s->meta = KMRP_HANDLE_NONE;
}

static void session_reset_tables(kmrp_session *s)
{
    if (!s)
        return;
    if (s->dir)
        kmrp_section_dir_clear(s->dir);
    if (s->strtab)
        kmrp_strtab_reset(s->strtab);
    if (s->decoder)
        kmrp_decoder_reset(s->decoder);
    if (s->pages)
        kmrp_page_cache_reset(s->pages);
    if (s->rec_cache)
        kmrp_rec_cache_reset(s->rec_cache);
    if (s->derived)
        kmrp_derived_index_reset(s->derived);
    if (s->checkpoint)
        kmrp_checkpoint_clear(s->checkpoint);
    kmrp_slab_reset(&s->slab);
    session_clear_handles(s);
    s->index_ready = 0;
    s->xrefs_ready = 0;
    s->validated = 0;
    s->legacy = 0;
}

kmrp_session *kmrp_session_create(const kmrp_options *opt)
{
    kmrp_session *s;
    kmrp_options local;
    kmrp_status st;

    s = (kmrp_session *)calloc(1, sizeof(*s));
    if (!s)
        return NULL;

    if (opt)
        s->opts = *opt;
    else {
        kmrp_options_init(&local);
        s->opts = local;
    }

    st = kmrp_slab_init(&s->slab, s->opts.slab_initial_bytes,
                        s->opts.slab_max_bytes);
    if (st != KMRP_OK) {
        free(s);
        return NULL;
    }

    s->dir = (struct kmrp_section_dir *)calloc(1, sizeof(kmrp_section_dir));
    if (!s->dir)
        goto fail;
    kmrp_section_dir_init(s->dir);

    s->strtab = kmrp_strtab_create();
    s->decoder = kmrp_decoder_create(s->opts.decoder_scratch
                                         ? s->opts.decoder_scratch
                                         : 4096u);
    s->pages = kmrp_page_cache_create(s->opts.page_cache_pages
                                          ? s->opts.page_cache_pages
                                          : 32u,
                                      s->opts.page_size ? s->opts.page_size
                                                        : 4096u);
    s->rec_cache = kmrp_rec_cache_create(s->opts.rec_cache_slots
                                             ? s->opts.rec_cache_slots
                                             : 256u);
    s->derived = kmrp_derived_index_create();
    s->checkpoint = kmrp_checkpoint_create();

    if (!s->strtab || !s->decoder || !s->pages || !s->rec_cache || !s->derived ||
        !s->checkpoint)
        goto fail;

    s->epoch = 1u;
    kmrp_diag_clear(&s->diag);
    memset(&s->stats, 0, sizeof(s->stats));
    return s;

fail:
    kmrp_session_destroy(s);
    return NULL;
}

void kmrp_session_destroy(kmrp_session *s)
{
    if (!s)
        return;
    kmrp_close(s);
    if (s->checkpoint)
        kmrp_checkpoint_destroy(s->checkpoint);
    if (s->derived)
        kmrp_derived_index_destroy(s->derived);
    if (s->rec_cache)
        kmrp_rec_cache_destroy(s->rec_cache);
    if (s->pages)
        kmrp_page_cache_destroy(s->pages);
    if (s->decoder)
        kmrp_decoder_destroy(s->decoder);
    if (s->strtab)
        kmrp_strtab_destroy(s->strtab);
    free(s->dir);
    session_clear_handles(s);
    kmrp_owned_buf_clear(&s->package);
    kmrp_slab_destroy(&s->slab);
    free(s);
}

kmrp_status kmrp_session_reset(kmrp_session *s)
{
    if (!s)
        return KMRP_ERR_STATE;
    session_reset_tables(s);
    kmrp_owned_buf_clear(&s->package);
    s->open = 0;
    s->epoch += 1u;
    if (s->epoch == 0u)
        s->epoch = 1u;
    kmrp_diag_clear(&s->diag);
    kmrp_session_emit(s, KMRP_EV_RESET, s->epoch, 0u);
    return KMRP_OK;
}

kmrp_status kmrp_session_set_observer(kmrp_session *s, kmrp_observer_fn fn,
                                      void *user)
{
    if (!s)
        return KMRP_ERR_STATE;
    s->observer = fn;
    s->observer_user = user;
    return KMRP_OK;
}

static kmrp_status session_finish_open(kmrp_session *s)
{
    kmrp_status st;
    kmrp_file_header hdr;
    kmrp_endian endian;

    st = kmrp_parse_header_bytes(s->package.data, s->package.len, &endian, &hdr,
                                 &s->diag);
    if (st != KMRP_OK)
        return st;

    if (hdr.version == KMRP_VERSION_LEGACY) {
        if (!s->opts.allow_legacy) {
            kmrp_diag_set(&s->diag, KMRP_ERR_LEGACY, 0u, 0u, 0u,
                          "legacy package not allowed");
            return KMRP_ERR_LEGACY;
        }
        s->legacy = 1;
    }

    st = kmrp_parse_package(s);
    if (st != KMRP_OK)
        return st;

    if (s->pages) {
        st = kmrp_page_cache_bind(s->pages, s->package.data, s->package.len,
                                  s->epoch, kmrp_slab_generation(&s->slab));
        if (st != KMRP_OK)
            return st;
    }

    if (s->opts.build_derived_index) {
        st = kmrp_build_index(s);
        if (st != KMRP_OK)
            return st;
    }

    s->open = 1;
    s->stats.bytes_read += s->package.len;
    kmrp_observer_open(s, (uint32_t)s->package.len);
    return KMRP_OK;
}

kmrp_status kmrp_open_memory(kmrp_session *s, const uint8_t *data, size_t len)
{
    kmrp_status st;
    kmrp_package_frame frame;

    if (!s || !data || len == 0)
        return KMRP_ERR_STATE;
    if (s->open)
        kmrp_session_reset(s);

    memset(&frame, 0, sizeof(frame));
    st = kmrp_package_load_into_session(s, data, len, 1, &frame);
    if (st != KMRP_OK)
        return st;

    return session_finish_open(s);
}

kmrp_status kmrp_open_file(kmrp_session *s, const char *path)
{
    kmrp_status st;
    kmrp_package_frame frame;

    if (!s || !path)
        return KMRP_ERR_STATE;
    if (s->open)
        kmrp_session_reset(s);

    memset(&frame, 0, sizeof(frame));
    st = kmrp_package_read_file(s, path, &frame);
    if (st != KMRP_OK)
        return st;

    return session_finish_open(s);
}

kmrp_status kmrp_close(kmrp_session *s)
{
    if (!s)
        return KMRP_ERR_STATE;
    if (!s->open && s->package.len == 0)
        return KMRP_OK;
    kmrp_observer_close(s);
    session_reset_tables(s);
    kmrp_owned_buf_clear(&s->package);
    s->open = 0;
    return KMRP_OK;
}

kmrp_status kmrp_reopen_memory(kmrp_session *s, const uint8_t *data, size_t len)
{
    kmrp_status st;
    if (!s)
        return KMRP_ERR_STATE;
    st = kmrp_close(s);
    if (st != KMRP_OK)
        return st;
    s->epoch += 1u;
    if (s->epoch == 0u)
        s->epoch = 1u;
    s->stats.reopens += 1u;
    kmrp_session_emit(s, KMRP_EV_REOPEN, s->epoch, (uint32_t)len);
    return kmrp_open_memory(s, data, len);
}

kmrp_status kmrp_build_index(kmrp_session *s)
{
    kmrp_status st;
    if (!s || !s->derived)
        return KMRP_ERR_STATE;
    st = kmrp_derived_index_build(s->derived, s);
    if (st != KMRP_OK)
        return st;
    s->index_ready = 1;
    return KMRP_OK;
}

kmrp_status kmrp_validate(kmrp_session *s)
{
    if (!s)
        return KMRP_ERR_STATE;
    return kmrp_validate_session(s);
}

kmrp_status kmrp_resolve_xrefs(kmrp_session *s)
{
    kmrp_status st;
    if (!s)
        return KMRP_ERR_STATE;
    st = kmrp_xref_resolve_all(s);
    if (st != KMRP_OK)
        return st;
    s->xrefs_ready = 1;
    return KMRP_OK;
}

uint32_t kmrp_worklog_count(const kmrp_session *s)
{
    return s ? s->worklog_len : 0u;
}
uint32_t kmrp_fault_count(const kmrp_session *s)
{
    return s ? s->fault_len : 0u;
}
uint32_t kmrp_part_count(const kmrp_session *s)
{
    return s ? s->part_len : 0u;
}
uint32_t kmrp_xref_count(const kmrp_session *s)
{
    return s ? s->xref_len : 0u;
}
uint32_t kmrp_sensor_count(const kmrp_session *s)
{
    return s ? s->sensor_len : 0u;
}
uint32_t kmrp_string_count(const kmrp_session *s)
{
    return (s && s->strtab) ? kmrp_strtab_count(s->strtab) : 0u;
}

static kmrp_status lookup_by_handle_list(kmrp_session *s, kmrp_handle *arr,
                                         uint32_t len, uint32_t id,
                                         kmrp_rec_kind kind, kmrp_rec_view *out)
{
    uint32_t i;
    kmrp_status st;
    uint32_t gen;

    if (!s || !out)
        return KMRP_ERR_STATE;

    gen = kmrp_slab_generation(&s->slab);
    if (s->rec_cache) {
        st = kmrp_rec_cache_lookup(s->rec_cache, (uint32_t)kind, id, gen, out);
        if (st == KMRP_OK) {
            s->stats.cache_hits += 1u;
            return KMRP_OK;
        }
        s->stats.cache_misses += 1u;
    }

    if (s->derived && s->index_ready) {
        kmrp_handle h = KMRP_HANDLE_NONE;
        if (kind == KMRP_REC_WORKLOG)
            st = kmrp_derived_index_lookup_work(s->derived, id, &h);
        else if (kind == KMRP_REC_FAULT)
            st = kmrp_derived_index_lookup_fault(s->derived, id, &h);
        else if (kind == KMRP_REC_PART)
            st = kmrp_derived_index_lookup_part(s->derived, id, &h);
        else
            st = KMRP_ERR_NOTFOUND;
        if (st == KMRP_OK)
            return kmrp_slab_bind_view(&s->slab, h, out);
    }

    for (i = 0; i < len; i++) {
        if (kmrp_slab_id(&s->slab, arr[i]) == id)
            return kmrp_slab_bind_view(&s->slab, arr[i], out);
    }
    return KMRP_ERR_NOTFOUND;
}

kmrp_status kmrp_lookup_worklog(kmrp_session *s, uint32_t id, kmrp_rec_view *out)
{
    return lookup_by_handle_list(s, s ? s->worklogs : NULL,
                                 s ? s->worklog_len : 0u, id, KMRP_REC_WORKLOG,
                                 out);
}

kmrp_status kmrp_lookup_fault(kmrp_session *s, uint32_t id, kmrp_rec_view *out)
{
    return lookup_by_handle_list(s, s ? s->faults : NULL, s ? s->fault_len : 0u,
                                 id, KMRP_REC_FAULT, out);
}

kmrp_status kmrp_lookup_part(kmrp_session *s, uint32_t id, kmrp_rec_view *out)
{
    return lookup_by_handle_list(s, s ? s->parts : NULL, s ? s->part_len : 0u,
                                 id, KMRP_REC_PART, out);
}

kmrp_status kmrp_get_aircraft(kmrp_session *s, kmrp_rec_view *out)
{
    if (!s || !out)
        return KMRP_ERR_STATE;
    return kmrp_slab_bind_view(&s->slab, s->aircraft, out);
}

kmrp_status kmrp_get_meta(kmrp_session *s, kmrp_rec_view *out)
{
    if (!s || !out)
        return KMRP_ERR_STATE;
    return kmrp_slab_bind_view(&s->slab, s->meta, out);
}

kmrp_status kmrp_string_at(kmrp_session *s, uint32_t idx, const char **out,
                           size_t *len)
{
    if (!s || !s->strtab)
        return KMRP_ERR_STATE;
    return kmrp_strtab_get(s->strtab, idx, out, len);
}

/*
 * Warm the record cache with handle-bound views, then mark them hot for the
 * current session epoch. Export paths prefer the hot set for low-latency
 * table dumps after an index warm-up.
 */
kmrp_status kmrp_warm_rec_cache(kmrp_session *s)
{
    uint32_t i;
    kmrp_rec_view view;
    kmrp_status st;

    if (!s || !s->rec_cache)
        return KMRP_ERR_STATE;

    for (i = 0; i < s->worklog_len; i++) {
        st = kmrp_slab_bind_view(&s->slab, s->worklogs[i], &view);
        if (st != KMRP_OK)
            continue;
        (void)kmrp_rec_cache_put(s->rec_cache, &view);
    }
    for (i = 0; i < s->fault_len; i++) {
        st = kmrp_slab_bind_view(&s->slab, s->faults[i], &view);
        if (st != KMRP_OK)
            continue;
        (void)kmrp_rec_cache_put(s->rec_cache, &view);
    }
    for (i = 0; i < s->part_len; i++) {
        st = kmrp_slab_bind_view(&s->slab, s->parts[i], &view);
        if (st != KMRP_OK)
            continue;
        (void)kmrp_rec_cache_put(s->rec_cache, &view);
    }

    if (s->opts.flags & KMRP_OPT_F_PIN_HOT)
        kmrp_rec_cache_mark_hot_all(s->rec_cache, s->epoch);
    else
        kmrp_rec_cache_mark_hot_all(s->rec_cache, s->epoch);

    return KMRP_OK;
}

/*
 * Drive page-cache churn and optional scratch allocations so sessions under
 * load exercise eviction and slab capacity headroom.
 */
kmrp_status kmrp_force_cache_pressure(kmrp_session *s, uint32_t passes)
{
    uint32_t p, i, pages;
    const uint8_t *ptr;
    size_t plen;
    kmrp_status st;
    uint8_t pad[64];
    kmrp_handle h;

    if (!s || !s->open)
        return KMRP_ERR_STATE;
    if (passes == 0u)
        passes = 1u;

    pages = s->pages ? kmrp_page_cache_page_count(s->pages) : 0u;
    for (p = 0; p < passes; p++) {
        for (i = 0; i < pages; i++) {
            st = kmrp_page_cache_pin(s->pages, i, &ptr, &plen);
            if (st == KMRP_OK)
                (void)kmrp_page_cache_release(s->pages, i);
        }
        /* Extra slab occupancy to encourage growth under modest initial caps. */
        memset(pad, (int)(p & 0xffu), sizeof(pad));
        st = kmrp_slab_alloc_copy(&s->slab, (uint32_t)KMRP_REC_EXT,
                                 0xff000000u | p, pad, sizeof(pad), &h);
        if (st == KMRP_OK) {
            kmrp_session_note_slab_activity(s);
            (void)kmrp_session_push_handle(&s->exts, &s->ext_len, &s->ext_cap,
                                           h);
        } else if (st != KMRP_ERR_FULL) {
            return st;
        }
    }

    if (s->pages) {
        uint32_t dropped = kmrp_page_cache_drop_stale(s->pages);
        s->stats.cache_evictions += dropped;
        if (dropped)
            kmrp_observer_cache_evict(s, dropped);
    }
    return KMRP_OK;
}

kmrp_status kmrp_ingest_extension(kmrp_session *s, const uint8_t *ext,
                                  size_t len)
{
    kmrp_status st;
    uint32_t count;
    uint32_t before_grows;

    if (!s || !s->open || !ext || len < 4u)
        return KMRP_ERR_STATE;
    if (!s->decoder)
        return KMRP_ERR_STATE;

    before_grows = kmrp_slab_grow_count(&s->slab);
    count = (uint32_t)(len / 28u);
    if (count == 0u)
        count = 1u;

    kmrp_decoder_set_endian(s->decoder, s->dir ? s->dir->endian : KMRP_ENDIAN_LE);
    st = kmrp_decoder_extn(s->decoder, s, ext, len, count);
    if (st != KMRP_OK)
        return st;

    kmrp_session_note_slab_activity(s);
    if (kmrp_slab_grow_count(&s->slab) != before_grows)
        s->stats.slab_grows = kmrp_slab_grow_count(&s->slab);

    if (s->opts.build_derived_index)
        (void)kmrp_build_index(s);

    return KMRP_OK;
}

const kmrp_diag *kmrp_last_diag(const kmrp_session *s)
{
    return s ? &s->diag : NULL;
}

const kmrp_stats *kmrp_session_stats(const kmrp_session *s)
{
    return s ? &s->stats : NULL;
}

uint32_t kmrp_session_epoch(const kmrp_session *s)
{
    return s ? s->epoch : 0u;
}

uint32_t kmrp_session_slab_generation(const kmrp_session *s)
{
    return s ? kmrp_slab_generation(&s->slab) : 0u;
}

const char *kmrp_version_string(void)
{
    return KEELSON_VERSION;
}
