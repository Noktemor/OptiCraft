#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG -pthread ${CXXFLAGS:-} -I"$source_root/src" \
  "$root/tests/tick_exception_boundary.cpp" "$source_root/src/core/game/Tick.cpp" -o "$tmp/test"
timeout 12s "$tmp/test"
