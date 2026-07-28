# Fuzzing

Keelson provides libFuzzer harnesses suitable for ClusterFuzzLite / OSS-Fuzz continuous fuzzing. Harnesses live under `fuzz/` and share seed corpora under `corpora/`.

## Harnesses

| Target | Source | Seed corpus |
|--------|--------|-------------|
| `package_session_fuzzer` | `fuzz/package_session_fuzzer.c` | `corpora/package_session/` |
| `meta_query_fuzzer` | `fuzz/meta_query_fuzzer.c` | `corpora/meta_query/` |
| `stream_cache_fuzzer` | `fuzz/stream_cache_fuzzer.c` | `corpora/stream_cache/` |
| `export_rebuild_fuzzer` | `fuzz/export_rebuild_fuzzer.c` | `corpora/export_rebuild/` |
| `repair_reopen_fuzzer` | `fuzz/repair_reopen_fuzzer.c` | `corpora/repair_reopen/` |

Shared seeds may also be placed in `corpora/shared/` and merged into individual corpora as needed.

Each harness exposes the standard LLVMFuzzer entry point:

```c
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
```

Inputs are typically treated as candidate KMRP byte streams (or command-like prefixes followed by package bytes, depending on the harness). Harnesses must not crash on arbitrary input; they exercise open, parse, validate, export, recover, and reopen paths through the public and internal session APIs.

## Local build

Requires Clang with libFuzzer support.

```bash
CC=clang cmake -S . -B build-fuzz \
  -DCMAKE_BUILD_TYPE=Debug \
  -DKEELSON_BUILD_FUZZERS=ON \
  -DKEELSON_BUILD_TESTS=OFF \
  -DKEELSON_BUILD_TOOLS=OFF \
  -DKEELSON_BUILD_EXAMPLES=OFF
cmake --build build-fuzz -j
```

CMake applies:

```
-fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer
```

to each fuzzer target (compile and link), with `-g -O1`.

## Running a harness

```bash
./build-fuzz/package_session_fuzzer corpora/package_session corpora/shared \
  -max_len=65536 -rss_limit_mb=2048
```

Useful flags:

| Flag | Purpose |
|------|---------|
| `-max_total_time=N` | Stop after N seconds |
| `-max_len=N` | Cap input size |
| `-jobs=N` / `-workers=N` | Parallel fuzzing |
| `-artifact_prefix=out/` | Write crash/timeout artifacts |

Reproduce a crash:

```bash
./build-fuzz/package_session_fuzzer path/to/crash-file
```

## ClusterFuzzLite / OSS-Fuzz layout

A typical continuous-fuzzing setup mirrors OSS-Fuzz:

```
.clusterfuzzlite/
  Dockerfile          # base image + project checkout
  build.sh            # invoke cmake with KEELSON_BUILD_FUZZERS=ON, copy binaries + corpora
  project.yaml        # language: c, fuzzing engines, sanitizers
```

`build.sh` should:

1. Configure with `KEELSON_BUILD_FUZZERS=ON`.
2. Build all `*_fuzzer` targets.
3. Copy binaries to `$OUT`.
4. Package each corpus directory as `$OUT/<fuzzer_name>_seed_corpus.zip` (OSS-Fuzz convention).

Sanitizers commonly enabled in CI: address, undefined, and (where supported) memory. Keep corpus zips small; prefer diverse valid and truncated KMRP headers over large sensor dumps.

## Notes

- Fuzzers are off by default (`KEELSON_BUILD_FUZZERS=OFF`) so normal developer builds stay simple.
- Do not commit crash artifacts (`crash-*`, `leak-*`, `timeout-*`); they are gitignored.
