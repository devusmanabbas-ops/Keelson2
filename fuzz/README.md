# Keelson ClusterFuzzLite / libFuzzer harnesses

Five fuzz targets exercise the public KMRP session API against arbitrary
byte inputs (typically treated as in-memory packages):

| Target | Focus |
|--------|--------|
| `package_session_fuzzer` | open, index, validate, close |
| `meta_query_fuzzer` | xref resolve and record / string lookups |
| `stream_cache_fuzzer` | small page cache, pressure, cursors |
| `export_rebuild_fuzzer` | warm/pressure, optional extension ingest, export |
| `repair_reopen_fuzzer` | checkpoint, reopen, migrate, recover, summary |

## Local build

```bash
cmake -S . -B build-fuzz -DKEELSON_BUILD_FUZZERS=ON \
  -DKEELSON_BUILD_TESTS=OFF -DKEELSON_BUILD_TOOLS=OFF
cmake --build build-fuzz
```

## Seed corpora

```bash
cmake -S . -B build -DKEELSON_BUILD_TOOLS=ON
cmake --build build --target write_seeds
./build/write_seeds
```

Seeds land in `corpora/shared` and per-target directories. ClusterFuzzLite
packs them via `.clusterfuzzlite/build.sh`.
