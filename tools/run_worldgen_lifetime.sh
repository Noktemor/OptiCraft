#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
${CXX:-c++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} -Itests/stubs/worldgen_lifetime -Isrc tests/worldgen_lifetime.cpp -o "$TMP/test"
timeout 15s "$TMP/test"
