# Compatibility — legacy v1 worklog packing

KMRP format version **1** uses a shorter worklog wire record. Version **2** (current) extends each worklog row by eight bytes for optional extension payload linkage.

## Wire sizes

| Format | Macro | Bytes | Trailing fields |
|--------|-------|-------|-----------------|
| v1 | `KMRP_WIRE_WORKLOG_V1` | 40 | ends at `flags` |
| v2 | `KMRP_WIRE_WORKLOG` | 48 | `ext_payload_off`, `ext_payload_len` |

Shared prefix (offsets):

| Offset | Type | Field |
|--------|------|-------|
| 0 | u32 | `id` |
| 4 | u32 | `station_str` |
| 8 | u32 | `tech_str` |
| 12 | u32 | `description_str` |
| 16 | u32 | `ata_ref` |
| 20 | u32 | `opened_utc` |
| 24 | u32 | `closed_utc` |
| 28 | u16 | `status` |
| 30 | u16 | `severity` |
| 32 | u32 | `hours_spent_x100` |
| 36 | u32 | `flags` |
| 40 | u32 | `ext_payload_off` (v2 only) |
| 44 | u32 | `ext_payload_len` (v2 only) |

On v1 decode, extension fields are set to zero in memory.

## Opening v1 packages

- Header `version` must be `1`.
- Session option `allow_legacy` must be non-zero (default). Otherwise open returns `KMRP_ERR_LEGACY`.
- The session sets an internal legacy flag; other sections (STRT, ACFT, FCOD, …) use the same layouts as v2.

## Detecting packing inside WLOG

When migrating or decoding, the library prefers v1 packing when the section `length`:

- divides evenly by 40, and
- does **not** divide evenly by 48,

or when `record_count × 40` fits the section length. If length divides cleanly by 48 only, rows are treated as current packing.

## Migration

```c
kmrp_status kmrp_migrate_legacy(kmrp_session *s);
```

Effects:

1. Re-read WLOG rows with the v1 decoder into full in-memory `kmrp_worklog` structs.
2. Clear `ext_payload_off` / `ext_payload_len` when no usable `EXTN` section is present.
3. Promote `META.schema_rev` to the current version when lower.
4. Clear the session legacy flag; validation must be re-run if needed.

Migration refuses with `KMRP_ERR_LEGACY` if `allow_legacy` is zero.

## Writers

New packages should write **version 2** and 48-byte worklogs. Export paths (`kmrp_export_package`) emit the current packing. Keep v1 readers in the field only for historical archives.
