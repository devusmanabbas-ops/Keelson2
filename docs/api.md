# Public API

Header: `include/keelson/keelson.h`  
Supporting types: `kmrp_types.h`, `kmrp_err.h`

Link against the `keelson` library and add `include/` to the include path.

## Options

```c
void kmrp_options_init(kmrp_options *opt);
```

| Field | Default (after init) | Notes |
|-------|----------------------|-------|
| `flags` | `KMRP_OPT_F_NONE` | See flag bits below |
| `page_cache_pages` | 32 | Page cache slots |
| `page_size` | 4096 | Bytes per page |
| `slab_initial_bytes` | 2048 | Initial arena |
| `slab_max_bytes` | 8 MiB | Cap |
| `rec_cache_slots` | 256 | Record view cache |
| `decoder_scratch` | 4096 | Decoder scratch buffer |
| `allow_legacy` | 1 | Accept format v1 |
| `strict_crc` | 0 | Fail on CRC mismatch |
| `build_derived_index` | 1 | Build id maps on open |
| `observe_events` | 0 | Enable observer emissions |

Flag bits:

- `KMRP_OPT_F_LAZY_SENSORS` — defer heavy sensor sample materialization
- `KMRP_OPT_F_PIN_HOT` — pin hot record-cache entries for export
- `KMRP_OPT_F_EXPORT_COMPACT` — compact export layout
- `KMRP_OPT_F_RECOVER_SOFT` — prefer soft recovery behaviors

## Session lifecycle

```c
kmrp_session *kmrp_session_create(const kmrp_options *opt);
void          kmrp_session_destroy(kmrp_session *s);
kmrp_status   kmrp_session_reset(kmrp_session *s);
kmrp_status   kmrp_session_set_observer(kmrp_session *s, kmrp_observer_fn fn, void *user);

kmrp_status   kmrp_open_memory(kmrp_session *s, const uint8_t *data, size_t len);
kmrp_status   kmrp_open_file(kmrp_session *s, const char *path);
kmrp_status   kmrp_close(kmrp_session *s);
kmrp_status   kmrp_reopen_memory(kmrp_session *s, const uint8_t *data, size_t len);
```

## Index, validate, xrefs

```c
kmrp_status kmrp_build_index(kmrp_session *s);
kmrp_status kmrp_validate(kmrp_session *s);
kmrp_status kmrp_resolve_xrefs(kmrp_session *s);
```

## Counts and lookup

```c
uint32_t kmrp_worklog_count(const kmrp_session *s);
uint32_t kmrp_fault_count(const kmrp_session *s);
uint32_t kmrp_part_count(const kmrp_session *s);
uint32_t kmrp_xref_count(const kmrp_session *s);
uint32_t kmrp_sensor_count(const kmrp_session *s);
uint32_t kmrp_string_count(const kmrp_session *s);

kmrp_status kmrp_lookup_worklog(kmrp_session *s, uint32_t id, kmrp_rec_view *out);
kmrp_status kmrp_lookup_fault(kmrp_session *s, uint32_t id, kmrp_rec_view *out);
kmrp_status kmrp_lookup_part(kmrp_session *s, uint32_t id, kmrp_rec_view *out);
kmrp_status kmrp_get_aircraft(kmrp_session *s, kmrp_rec_view *out);
kmrp_status kmrp_get_meta(kmrp_session *s, kmrp_rec_view *out);
kmrp_status kmrp_string_at(kmrp_session *s, uint32_t idx, const char **out, size_t *len);
```

`kmrp_rec_view` borrows `data` for the recorded slab generation. Do not retain raw pointers across allocations that may grow the slab without checking `kmrp_session_slab_generation`.

## Cursor

```c
kmrp_cursor *kmrp_cursor_open(kmrp_session *s, kmrp_rec_kind kind);
kmrp_status  kmrp_cursor_next(kmrp_cursor *c, kmrp_rec_view *out);
void         kmrp_cursor_close(kmrp_cursor *c);
```

## Cache and extensions

```c
kmrp_status kmrp_warm_rec_cache(kmrp_session *s);
kmrp_status kmrp_force_cache_pressure(kmrp_session *s, uint32_t passes);
kmrp_status kmrp_ingest_extension(kmrp_session *s, const uint8_t *ext, size_t len);
```

## Export

```c
kmrp_export_buf *kmrp_export_buf_create(void);
void             kmrp_export_buf_destroy(kmrp_export_buf *b);
const uint8_t   *kmrp_export_buf_data(const kmrp_export_buf *b);
size_t           kmrp_export_buf_size(const kmrp_export_buf *b);
void             kmrp_export_buf_clear(kmrp_export_buf *b);

kmrp_status kmrp_export_summary(kmrp_session *s, kmrp_export_buf *buf);
kmrp_status kmrp_export_worklog_table(kmrp_session *s, kmrp_export_buf *buf);
kmrp_status kmrp_export_package(kmrp_session *s, kmrp_export_buf *buf);
```

## Checkpoint, recover, legacy

```c
kmrp_status kmrp_checkpoint_save(kmrp_session *s);
kmrp_status kmrp_checkpoint_restore(kmrp_session *s);
kmrp_status kmrp_recover_package(kmrp_session *s, const uint8_t *data, size_t len);
kmrp_status kmrp_migrate_legacy(kmrp_session *s);
```

## Diagnostics and introspection

```c
const kmrp_diag  *kmrp_last_diag(const kmrp_session *s);
const kmrp_stats *kmrp_session_stats(const kmrp_session *s);
uint32_t          kmrp_session_epoch(const kmrp_session *s);
uint32_t          kmrp_session_slab_generation(const kmrp_session *s);
const char       *kmrp_version_string(void);
```

Status codes live in `kmrp_status` (`KMRP_OK`, `KMRP_ERR_FORMAT`, `KMRP_ERR_CHECKSUM`, …). Use `kmrp_status_string` for printable names. `kmrp_diag` carries section tag, record id, offset, and a short message.

## Observer

```c
typedef void (*kmrp_observer_fn)(kmrp_event ev, uint32_t a, uint32_t b, void *user);
```

Events include open/close/reset, section progress, cache eviction, slab grow, export, recover, and reopen. Meaningful only when `observe_events` is enabled and an observer is installed.

## Record kinds

From `kmrp_types.h`: `KMRP_REC_STRING`, `AIRCRAFT`, `WORKLOG`, `FAULT`, `PART`, `XREF`, `SENSOR`, `META`, `INDEX`, `EXT`. On-wire structs (`kmrp_worklog`, `kmrp_fault`, …) match the documented wire layouts in [format.md](format.md).
