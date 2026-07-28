/* Keelson — public API for KMRP maintenance record packages. */
#ifndef KEELSON_H
#define KEELSON_H

#include "keelson/kmrp_err.h"
#include "keelson/kmrp_types.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kmrp_session kmrp_session;
typedef struct kmrp_cursor kmrp_cursor;
typedef struct kmrp_export_buf kmrp_export_buf;

typedef struct kmrp_options {
    uint32_t flags;
    uint32_t page_cache_pages;
    uint32_t page_size;
    uint32_t slab_initial_bytes;
    uint32_t slab_max_bytes;
    uint32_t rec_cache_slots;
    uint32_t decoder_scratch;
    int      allow_legacy;
    int      strict_crc;
    int      build_derived_index;
    int      observe_events;
} kmrp_options;

#define KMRP_OPT_F_NONE           0u
#define KMRP_OPT_F_LAZY_SENSORS   (1u << 0)
#define KMRP_OPT_F_PIN_HOT        (1u << 1)
#define KMRP_OPT_F_EXPORT_COMPACT (1u << 2)
#define KMRP_OPT_F_RECOVER_SOFT   (1u << 3)

typedef enum kmrp_event {
    KMRP_EV_OPEN = 1,
    KMRP_EV_CLOSE = 2,
    KMRP_EV_RESET = 3,
    KMRP_EV_SECTION = 4,
    KMRP_EV_CACHE_EVICT = 5,
    KMRP_EV_SLAB_GROW = 6,
    KMRP_EV_EXPORT = 7,
    KMRP_EV_RECOVER = 8,
    KMRP_EV_REOPEN = 9
} kmrp_event;

typedef void (*kmrp_observer_fn)(kmrp_event ev, uint32_t a, uint32_t b, void *user);

typedef struct kmrp_stats {
    uint64_t bytes_read;
    uint64_t records_decoded;
    uint64_t cache_hits;
    uint64_t cache_misses;
    uint64_t cache_evictions;
    uint64_t slab_grows;
    uint64_t slab_bytes;
    uint64_t exports;
    uint64_t reopens;
    uint64_t repairs;
    uint64_t xref_resolved;
    uint64_t validation_warnings;
} kmrp_stats;

void          kmrp_options_init(kmrp_options *opt);
kmrp_session *kmrp_session_create(const kmrp_options *opt);
void          kmrp_session_destroy(kmrp_session *s);
kmrp_status   kmrp_session_reset(kmrp_session *s);
kmrp_status   kmrp_session_set_observer(kmrp_session *s, kmrp_observer_fn fn, void *user);

kmrp_status   kmrp_open_memory(kmrp_session *s, const uint8_t *data, size_t len);
kmrp_status   kmrp_open_file(kmrp_session *s, const char *path);
kmrp_status   kmrp_close(kmrp_session *s);
kmrp_status   kmrp_reopen_memory(kmrp_session *s, const uint8_t *data, size_t len);

kmrp_status   kmrp_build_index(kmrp_session *s);
kmrp_status   kmrp_validate(kmrp_session *s);
kmrp_status   kmrp_resolve_xrefs(kmrp_session *s);

uint32_t      kmrp_worklog_count(const kmrp_session *s);
uint32_t      kmrp_fault_count(const kmrp_session *s);
uint32_t      kmrp_part_count(const kmrp_session *s);
uint32_t      kmrp_xref_count(const kmrp_session *s);
uint32_t      kmrp_sensor_count(const kmrp_session *s);
uint32_t      kmrp_string_count(const kmrp_session *s);

kmrp_status   kmrp_lookup_worklog(kmrp_session *s, uint32_t id, kmrp_rec_view *out);
kmrp_status   kmrp_lookup_fault(kmrp_session *s, uint32_t id, kmrp_rec_view *out);
kmrp_status   kmrp_lookup_part(kmrp_session *s, uint32_t id, kmrp_rec_view *out);
kmrp_status   kmrp_get_aircraft(kmrp_session *s, kmrp_rec_view *out);
kmrp_status   kmrp_get_meta(kmrp_session *s, kmrp_rec_view *out);
kmrp_status   kmrp_string_at(kmrp_session *s, uint32_t idx, const char **out, size_t *len);

kmrp_cursor  *kmrp_cursor_open(kmrp_session *s, kmrp_rec_kind kind);
kmrp_status   kmrp_cursor_next(kmrp_cursor *c, kmrp_rec_view *out);
void          kmrp_cursor_close(kmrp_cursor *c);

kmrp_status   kmrp_warm_rec_cache(kmrp_session *s);
kmrp_status   kmrp_force_cache_pressure(kmrp_session *s, uint32_t passes);
kmrp_status   kmrp_ingest_extension(kmrp_session *s, const uint8_t *ext, size_t len);

kmrp_status   kmrp_export_summary(kmrp_session *s, kmrp_export_buf *buf);
kmrp_status   kmrp_export_worklog_table(kmrp_session *s, kmrp_export_buf *buf);
kmrp_status   kmrp_export_package(kmrp_session *s, kmrp_export_buf *buf);

kmrp_export_buf *kmrp_export_buf_create(void);
void             kmrp_export_buf_destroy(kmrp_export_buf *b);
const uint8_t   *kmrp_export_buf_data(const kmrp_export_buf *b);
size_t           kmrp_export_buf_size(const kmrp_export_buf *b);
void             kmrp_export_buf_clear(kmrp_export_buf *b);

kmrp_status   kmrp_checkpoint_save(kmrp_session *s);
kmrp_status   kmrp_checkpoint_restore(kmrp_session *s);
kmrp_status   kmrp_recover_package(kmrp_session *s, const uint8_t *data, size_t len);
kmrp_status   kmrp_migrate_legacy(kmrp_session *s);

const kmrp_diag  *kmrp_last_diag(const kmrp_session *s);
const kmrp_stats *kmrp_session_stats(const kmrp_session *s);
uint32_t          kmrp_session_epoch(const kmrp_session *s);
uint32_t          kmrp_session_slab_generation(const kmrp_session *s);

const char *kmrp_version_string(void);

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_H */
