# Contributing

## Language and style

- **C17** only (`CMAKE_C_STANDARD 17`, extensions off).
- Match existing naming: `kmrp_` prefix for public symbols, file-local `static` helpers.
- Prefer explicit sizes (`uint32_t`, `size_t`) over `int` for counts and offsets.
- Check all status returns; propagate `kmrp_status` and set `kmrp_diag` on failure paths.
- Keep public API changes in `include/keelson/`; internal headers stay under `src/`.
- Compile clean under `-Wall -Wextra -Wpedantic`.

Formatting expectations:

- 4-space indentation, no tabs.
- Braces on the same line for functions and control statements (K&R / existing tree style).
- Line length soft limit ~100 columns; break long diagnostic format strings as nearby code does.

## Scope of changes

- One logical change per PR (bugfix, format tweak, API addition, docs).
- Do not reformat unrelated files.
- Update [format.md](format.md) / [api.md](api.md) when wire layouts or public signatures change.
- Add or extend unit tests under `tests/` for decoder, validate, cache, export, and lifecycle behavior.

## Pull requests

1. Build and run tests locally:

   ```bash
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
   cmake --build build -j
   ctest --test-dir build --output-on-failure
   ```

2. Describe the problem, the approach, and any format/API impact.
3. Note compatibility: v1 packages, CRC strictness, and default options if behavior changes.
4. Keep commits focused; message should state *why*.

## Testing

- Prefer deterministic fixtures (`tests/kmrp_fixture.*`) over checked-in binary blobs when practical.
- When adding a fuzzer entry path, document the harness in [fuzzing.md](fuzzing.md) and add a minimal seed under `corpora/<name>/` if useful.

## License

Contributions are accepted under the BSD 3-Clause license in `LICENSE` (Copyright (c) 2024–2026 Keelson Contributors).
