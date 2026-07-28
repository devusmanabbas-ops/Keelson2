# Changelog

All notable changes to Keelson are documented in this file.

## [1.4.2] — 2026-07

- Stabilized slab handle generation tracking across reopen and checkpoint restore.
- Hardened section-directory overlap checks when a `FOOT` payload shares the trailer region.
- `kmrpctl dump` / `export` warm the record cache before writing tables.

## [1.4.1] — 2026-04

- Added soft recovery path (`kmrp_recover_package`) with tag-scan directory rebuild.
- Extended validation report counters for string, time, and xref issues.
- Fixed META wire decode padding before the `source_package` u64 field.

## [1.4.0] — 2026-01

- Package format version 2 as the default write path; version 1 worklogs remain readable with `allow_legacy`.
- Public session API: open/close, lookup, cursor, export buffers, checkpoint save/restore.
- CLI tool `kmrpctl` (`info`, `validate`, `export`, `dump`) and `examples/inspect_package`.
- Optional libFuzzer targets for ClusterFuzzLite / OSS-Fuzz style continuous fuzzing.
