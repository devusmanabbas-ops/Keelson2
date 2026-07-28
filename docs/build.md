# Build

## Prerequisites

- CMake 3.16 or newer
- C17 toolchain (`CMAKE_C_STANDARD` is set to 17; extensions are off)
- Optional: libFuzzer-capable Clang when building fuzzers

No third-party package managers are required. The tree is self-contained.

## Configure and build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Install headers and the static/shared library archive:

```bash
cmake --install build --prefix /usr/local
```

Public headers land under `include/keelson/` (`keelson.h`, `kmrp_types.h`, `kmrp_err.h`).

## CMake options

| Option | Default | Effect |
|--------|---------|--------|
| `KEELSON_BUILD_TESTS` | `ON` | Builds `keelson_tests` and registers `ctest` |
| `KEELSON_BUILD_TOOLS` | `ON` | Builds `kmrpctl` |
| `KEELSON_BUILD_EXAMPLES` | `ON` | Builds `keelson_inspect` from `examples/inspect_package.c` |
| `KEELSON_BUILD_FUZZERS` | `OFF` | Builds libFuzzer targets under `fuzz/` |

Example — library and tools only:

```bash
cmake -S . -B build \
  -DKEELSON_BUILD_TESTS=OFF \
  -DKEELSON_BUILD_EXAMPLES=OFF \
  -DKEELSON_BUILD_FUZZERS=OFF
cmake --build build
```

## Offline build

The project has no fetch-content or network downloads at configure time. To build on an air-gapped host:

1. Copy the full source tree (including `include/`, `src/`, `tools/`, `tests/`, `examples/`, and optionally `fuzz/` / `corpora/`).
2. Run CMake and the native toolchain as usual.
3. Do not pass `-DFETCHCONTENT_*` or similar; nothing in-tree uses them.

Seed corpora under `corpora/<harness>/` are optional and used only when running fuzzers.

## Sanitizers

Keelson does not define dedicated sanitizer CMake options for the main library. Pass flags through the usual CMake variables:

### AddressSanitizer + UndefinedBehaviorSanitizer (library / tests)

```bash
cmake -S . -B build-asan \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -g" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

### libFuzzer + ASan/UBSan

Enable the fuzzer targets; CMake applies `-fsanitize=fuzzer,address,undefined` to those executables:

```bash
CC=clang cmake -S . -B build-fuzz \
  -DCMAKE_BUILD_TYPE=Debug \
  -DKEELSON_BUILD_FUZZERS=ON \
  -DKEELSON_BUILD_TESTS=OFF
cmake --build build-fuzz
```

See [fuzzing.md](fuzzing.md) for harness names and corpus layout.

### Debug vs Release

Compiler flags on the `keelson` target:

- **Debug**: `-O0 -g`
- **Release**: `-O2`
- Always: `-Wall -Wextra -Wpedantic`

## Tests

```bash
cmake --build build --target keelson_tests
ctest --test-dir build --output-on-failure
```

## Targets produced

| Target | Role |
|--------|------|
| `keelson` | Core library |
| `kmrpctl` | CLI |
| `keelson_inspect` | Example reader |
| `keelson_tests` | Unit tests |
| `*_fuzzer` | Optional fuzz harnesses |
