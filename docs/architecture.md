# Architecture

Keelson centers on a `kmrp_session`: one open package, one slab arena, and coordinated caches. Decode is ordered by a parse state machine so string indices and identity sections are available before table and xref sections.

```
 open file/memory
        │
        ▼
 package_reader ──► header / footer / CRC framing
        │
        ▼
 section_dir ──────► directory entries, tag order, ranges
        │
        ▼
 parse_sm ─────────► STRT → ACFT/META → tables → XRIF → aux → FOOT
        │                 │
        │                 ▼
        │            decoder + endian_codec → slab allocations
        │
        ▼
 strtab / derived_index / page_cache / rec_cache
        │
        ▼
 validate / xref_resolve / cursor / export / checkpoint / recover
```

## Session

Owns options, diagnostics, stats, the package byte buffer, the slab, and pointers to subsystem objects. Epoch increments on reset/reopen; slab generation advances when the arena relocates. Public open paths (`kmrp_open_file`, `kmrp_open_memory`) load framing, run the parse SM, optionally build the derived index, then mark the session open.

## Slab

Contiguous record arena with `kmrp_handle` (slot + generation). Handles remain valid across growth; raw pointers from `kmrp_slab_ptr` are valid only for the current slab generation. Decoded records (worklogs, faults, parts, etc.) live here. Configurable via `slab_initial_bytes` / `slab_max_bytes`.

## Package reader

Loads bytes from memory or disk into an owned buffer, detects endianness from the header marker (`0xFFFE` LE / `0xFEFF` BE), parses the 48-byte file header and 32-byte footer, and optionally verifies header/body/section CRCs (`strict_crc`).

## Section directory

Decodes the section table at `section_off`. Each entry is 24 bytes: tag, flags, offset, length, record_count, crc32. Validates tag set, required `STRT`/`FOOT`, length vs wire size, overlap rules (footer may share trailer space), and per-tag record caps.

## Decoder

Tag-dispatched section decoders. Reads fixed wire rows through `endian_codec`, allocates slab slots, and pushes handles onto session arrays. Worklogs may be 40-byte (v1) or 48-byte (v2); sensors are header + sample blob.

## Parse state machine

Phases: `INIT` → `HEADER` → `DIRECTORY` → `STRT` → `IDENTITY` (ACFT/META) → `TABLES` (WLOG/FCOD/PART) → `XRIF` → `AUX` (SENS/EXTN/IDX1) → `FOOT` → `DONE`. Dependency order ensures string indices and identity exist before relational tables.

## String table (`strtab`)

Decodes `STRT`: `u32` count, then `(u16 len + bytes) × count`. Interns entries with FNV-1a open addressing. Record fields store string indices into this table; `kmrp_string_at` resolves them.

## Page cache

Fixed-size LRU over package byte windows (`page_size`, default 4096; `page_cache_pages` slots). Entries borrow into the bound package buffer and track package epoch + slab generation; stale pins are dropped on get. Used for windowed access without copying the whole package into secondary buffers.

## Record cache

LRU of `kmrp_rec_view` by `(kind, id)`. Ordinary lookup checks slab generation. Hot entries (`KMRP_OPT_F_PIN_HOT` / `kmrp_warm_rec_cache`) skip the generation check for the current session epoch — intended for export paths that hold views briefly.

## Derived index

Open-addressed id → handle maps for worklogs, faults, and parts. Built after parse when `build_derived_index` is set (default on), or via `kmrp_build_index`. Lookups power `kmrp_lookup_*`.

## Cross-references (`xref`)

`kmrp_resolve_xrefs` validates XRIF rows against live ids and builds CSR adjacency (work↔fault, work↔part, fault↔part, sensor→work). Kinds are defined in `kmrp_xref_kind`.

## Validate

Structural pass: string index bounds, time ordering, severity ranges, section agreements, id uniqueness. Sets `validated` on success; warnings accumulate in session stats.

## Cursor

`kmrp_cursor_open(kind)` iterates decoded records of one kind; `kmrp_cursor_next` fills a borrowed `kmrp_rec_view`. Views are tied to the slab generation observed at bind.

## Export

`kmrp_export_buf` growable buffers. Summary text, worklog table bytes, or a rebuilt package (`kmrp_export_package`). Compact mode via `KMRP_OPT_F_EXPORT_COMPACT`.

## Checkpoint

Lightweight snapshot of handles, flags, and metadata — not a deep slab copy. `kmrp_checkpoint_save` / `kmrp_checkpoint_restore` restore session bookkeeping to a prior coherent point within the same open package lifetime.

## Recover

Soft path when normal framing fails: scan for known four-byte section tags, rebuild a directory-like structure, best-effort decode. Public entry: `kmrp_recover_package`. Soften behavior with `KMRP_OPT_F_RECOVER_SOFT`.

## Legacy

Version-1 packages and 40-byte worklog rows. When `allow_legacy` is set, open accepts v1; `kmrp_migrate_legacy` rewrites in-memory worklogs to the current layout and clears EXTN payload fields when no extension section is present. See [compatibility.md](compatibility.md).
