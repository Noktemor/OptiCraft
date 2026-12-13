#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
src=${1:-$root}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
awk '/^void Chunk_Manager::recompute_sky_lighting\(/ {copy=1} copy && /^\/\/ -/ {exit} copy {print}' "$src/src/world/chunks/Chunk_Manager.cpp" > "$tmp/sky_recompute.inc"
grep -q 'void Chunk_Manager::recompute_sky_lighting' "$tmp/sky_recompute.inc" || exit 2
"${CXX:-g++}" -std=c++20 -O2 -g ${CXXFLAGS:-} -I"$tmp" -I"$src/src" "$root/tests/sliced_direct_sky.cpp" -o "$tmp/test"
"$tmp/test"
