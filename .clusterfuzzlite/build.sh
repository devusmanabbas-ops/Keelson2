#!/bin/bash
set -euo pipefail

# ClusterFuzzLite build for Keelson libFuzzer targets.
# Honors CFLAGS/CXXFLAGS from the platform; performs no network access.

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

if [ -z "${OUT:-}" ]; then
  echo "OUT is not set" >&2
  exit 1
fi

export CFLAGS="${CFLAGS:--O1 -g -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer}"

BUILD_DIR=build-fuzz
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"

cmake -S . -B "$BUILD_DIR" \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DKEELSON_BUILD_FUZZERS=ON \
  -DKEELSON_BUILD_TESTS=OFF \
  -DKEELSON_BUILD_TOOLS=OFF \
  -DKEELSON_BUILD_EXAMPLES=OFF \
  -DCMAKE_C_FLAGS="${CFLAGS}"

NPROC="$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)"
cmake --build "$BUILD_DIR" --parallel "$NPROC"

FUZZERS=(
  package_session_fuzzer
  meta_query_fuzzer
  stream_cache_fuzzer
  export_rebuild_fuzzer
  repair_reopen_fuzzer
)

for f in "${FUZZERS[@]}"; do
  cp "${BUILD_DIR}/${f}" "${OUT}/"
done

if [ -d corpora ]; then
  for f in "${FUZZERS[@]}"; do
    inputs=()
    if [ -d "corpora/${f}" ]; then
      while IFS= read -r -d '' seed; do
        inputs+=("$seed")
      done < <(find "corpora/${f}" -type f -print0 2>/dev/null)
    fi
    if [ -d corpora/shared ]; then
      while IFS= read -r -d '' seed; do
        inputs+=("$seed")
      done < <(find corpora/shared -type f -print0 2>/dev/null)
    fi
    if [ "${#inputs[@]}" -gt 0 ]; then
      zip -j -q "${OUT}/${f}_seed_corpus.zip" "${inputs[@]}"
    fi
  done
fi
