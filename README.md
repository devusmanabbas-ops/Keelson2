# Keelson

Keelson is a C17 library for reading and processing **KMRP** (Keelson Maintenance Record Package) files — binary packages used in avionics maintenance workflows to carry aircraft identity, worklogs, fault codes, parts, sensor samples, and cross-references in a single framed container.

The library focuses on deterministic decode, structural validation, and controlled export. A small CLI (`kmrpctl`) covers common inspect and export tasks.

## Features

- Open packages from file or memory (`kmrp_open_file` / `kmrp_open_memory`)
- Section-aware decode: `STRT`, `ACFT`, `WLOG`, `FCOD`, `PART`, `XRIF`, `SENS`, `META`, `IDX1`, `EXTN`, `FOOT`
- Format versions 1–2 (legacy v1 worklog packing supported when enabled)
- Session slab with stable handles, page/record caches, derived id index
- Validation, xref resolution, export buffers, checkpoint, soft recovery

## Requirements

- CMake ≥ 3.16
- A C17 compiler (Clang or GCC recommended)

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

Useful options (see [docs/build.md](docs/build.md)):

| Option | Default | Description |
|--------|---------|-------------|
| `KEELSON_BUILD_TESTS` | ON | Unit tests |
| `KEELSON_BUILD_TOOLS` | ON | `kmrpctl` |
| `KEELSON_BUILD_EXAMPLES` | ON | `keelson_inspect` |
| `KEELSON_BUILD_FUZZERS` | OFF | libFuzzer harnesses |

## Quick start (`kmrpctl`)

```bash
./build/kmrpctl info package.kmrp
./build/kmrpctl validate package.kmrp
./build/kmrpctl dump package.kmrp -
./build/kmrpctl export package.kmrp worklogs.bin
```

Minimal library usage:

```c
#include "keelson/keelson.h"

kmrp_options opt;
kmrp_options_init(&opt);
kmrp_session *s = kmrp_session_create(&opt);
if (kmrp_open_file(s, "package.kmrp") == KMRP_OK) {
    (void)kmrp_validate(s);
    printf("worklogs: %u\n", kmrp_worklog_count(s));
}
kmrp_session_destroy(s);
```

## Documentation

| Document | Contents |
|----------|----------|
| [docs/build.md](docs/build.md) | CMake options, offline build, sanitizers |
| [docs/architecture.md](docs/architecture.md) | Internal subsystems |
| [docs/api.md](docs/api.md) | Public API overview |
| [docs/format.md](docs/format.md) | KMRP binary format |
| [docs/compatibility.md](docs/compatibility.md) | Legacy v1 worklog packing |
| [docs/examples.md](docs/examples.md) | CLI and sample programs |
| [docs/fuzzing.md](docs/fuzzing.md) | Fuzzer harnesses and build |
| [docs/contributing.md](docs/contributing.md) | Style and PR expectations |

## License

BSD 3-Clause. See [LICENSE](LICENSE). Copyright (c) 2024–2026 Keelson Contributors.
