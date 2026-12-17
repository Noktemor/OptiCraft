#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
TMP=$(mktemp -d);trap 'rm -rf "$TMP"' EXIT
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} -Isrc tests/gpu_checkpoint_worker.cpp -o "$TMP/worker"
"$TMP/worker"
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} -Itests/stubs/chunk_table_failure -Isrc tests/chunk_table_allocation_failure.cpp -o "$TMP/table"
"$TMP/table"
"$TMP/table" set
