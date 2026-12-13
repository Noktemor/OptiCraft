#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG -pthread ${CXXFLAGS:-} \
    -I"$source_root/src" "$root/tests/tick_parallel_dispatch.cpp" \
    "$source_root/src/core/game/Tick.cpp" -o "$tmp/test"
timeout 10s "$tmp/test"
