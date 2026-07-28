# KMRP binary format

All multi-byte integers use the endianness declared in the file header. Tags are stored as four ASCII bytes interpreted as a big-endian `u32` constant (e.g. `'W''L''O''G'` → `0x574C4F47`).

## Magic and versions

| Bytes 0–3 | Meaning |
|-----------|---------|
| `K M R P` | Package magic |

| Version | Name | Notes |
|---------|------|-------|
| 1 | Legacy | 40-byte worklog rows; see [compatibility.md](compatibility.md) |
| 2 | Current | 48-byte worklog rows (`ext_payload_off` / `ext_payload_len`) |

Supported range: versions 1–2 (`KMRP_VERSION_MIN_SUPPORTED` … `MAX_SUPPORTED`).

## File layout

```
[ file header      48 bytes ]
[ section directory  N × 24 bytes ]
[ section payloads   …          ]
[ footer             32 bytes ]   ← also listed as a FOOT section entry
```

`section_off` in the header points at the directory (typically immediately after the header). Section payloads follow the directory in any order; the parse path consumes them by tag dependency, not file order.

## File header (48 bytes)

| Offset | Size | Field |
|--------|------|-------|
| 0 | 4 | `magic` — `KMRP` |
| 4 | 2 | `version` — 1 or 2 |
| 6 | 2 | `endian_marker` — `0xFFFE` (LE write) or `0xFEFF` (BE) |
| 8 | 4 | `flags` |
| 12 | 4 | `header_crc` — CRC32 of the header with this field zeroed |
| 16 | 4 | `section_count` — ≤ 64 |
| 20 | 4 | `section_off` — absolute offset of directory (≥ 48) |
| 24 | 8 | `package_id` |
| 32 | 4 | `created_utc` — Unix seconds |
| 36 | 4 | `reserved0` |
| 40 | 4 | `reserved1` |
| 44 | 4 | (padding to 48; included in CRC coverage) |

Exact packing matches `kmrp_file_header` in `kmrp_types.h`.

## Section directory entry (24 bytes)

| Offset | Size | Field |
|--------|------|-------|
| 0 | 4 | `tag` |
| 4 | 4 | `flags` |
| 8 | 4 | `offset` — absolute file offset of payload |
| 12 | 4 | `length` — payload bytes |
| 16 | 4 | `record_count` |
| 20 | 4 | `crc32` — CRC of payload (may be zero if unused) |

## Section types

| Tag | FourCC | Role |
|-----|--------|------|
| `STRT` | string table | Indexed strings |
| `ACFT` | aircraft | Single aircraft identity record |
| `WLOG` | worklog | Maintenance worklog table |
| `FCOD` | fault code | Fault / discrepancy table |
| `PART` | part | Part / material table |
| `XRIF` | xref | Cross-reference edges |
| `SENS` | sensor | Sensor headers + samples |
| `META` | meta | Facility / tool / schema metadata |
| `IDX1` | index | Optional on-disk record index |
| `EXTN` | extension | Opaque extension records |
| `FOOT` | footer | Trailer integrity block |

Limits (library caps): strings 8192, worklogs 4096, faults/parts 2048, xrefs 8192, sensors 512, sections 64.

### STRT

```
u32 count
repeat count:
  u16 len
  u8  bytes[len]     # no trailing NUL required on wire
```

Indices used elsewhere are zero-based into this table.

### ACFT (36 bytes)

`tail_str`, `type_str`, `serial_str`, `operator_str` (u32 indices), `ata_chapter`, `fleet_code` (u16), `hours_airframe`, `cycles`, `last_mx_utc`, `flags` (u32).

### WLOG

- **v2**: 48 bytes — fields through `flags`, then `ext_payload_off`, `ext_payload_len`
- **v1**: 40 bytes — same prefix through `flags`; no extension fields

### FCOD (32 bytes)

`id`, `code_str`, `message_str`, `system_str`, `raised_utc`, `class_code`, `phase`, `correlated_work`, `flags`.

### PART (36 bytes)

`id`, `part_no_str`, `serial_str`, `lot_str`, `vendor_str`, `qty_x100`, `unit`, `condition`, `installed_utc`, `flags`.

### XRIF (24 bytes)

`id`, `kind` (u16), `flags` (u16), `left_id`, `right_id`, `note_str`, `strength`.

Kinds:

| Value | Name |
|-------|------|
| 1 | `KMRP_XREF_WORK_FAULT` |
| 2 | `KMRP_XREF_WORK_PART` |
| 3 | `KMRP_XREF_FAULT_PART` |
| 4 | `KMRP_XREF_SENSOR_WORK` |
| 5 | `KMRP_XREF_EXT_LINK` |

### SENS

Repeated:

```
sensor_hdr (32 bytes) + sample_bytes[sample_bytes]
```

Header: `id`, `channel_str`, `unit_str`, `sample_count`, `sample_bytes`, `captured_utc`, `sample_format` (1=i16, 2=f32, 3=packed), `flags`, `work_link`. Sample payload capped at 256 KiB per record in the library.

### META (36 bytes)

Six u32 fields (`facility_str`, `tool_str`, `inspector_str`, `notes_str`, `schema_rev`, `flags`), 4 bytes pad, then `source_package` (u64).

### IDX1 (20 bytes × N)

`kind`, `id`, `section_tag`, `record_off`, `aux`.

### EXTN (28 bytes × N)

`id`, `type_str`, `payload_off`, `payload_len`, `parent_kind`, `parent_id`, `flags`. Payload bytes live elsewhere in the package (often overlapping EXTN/aux regions referenced by offset).

### FOOT

See footer below. The directory usually references the same 32-byte trailer; readers accept footer overlap with that region.

## Cross-references

XRIF rows are edges between typed ids. Resolution checks that `left_id` / `right_id` exist for the kind’s endpoint tables and builds adjacency for query. Worklog `ext_payload_*` fields (v2) point into extension payload regions when EXTN is present.

## Footer (32 bytes)

| Offset | Size | Field |
|--------|------|-------|
| 0 | 4 | `tag` — `FOOT` |
| 4 | 4 | `flags` |
| 8 | 4 | `body_crc` — CRC32 from end of header through start of footer |
| 12 | 4 | `section_crc` — CRC32 of the directory bytes |
| 16 | 8 | `package_id` — should match header |
| 24 | 4 | `total_bytes` — full package length |
| 28 | 4 | `reserved` |

With `strict_crc=0`, mismatched CRCs may be reported as warnings rather than hard failures, depending on the verification path.
