#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
src=${1:-$root}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
awk '/^void Chunk_Manager::relight_block_light_new_chunks\(/ {copy=1} copy && /^namespace \{/ {exit} copy {print}' "$src/src/world/chunks/Chunk_Manager.cpp" > "$work/light_body.inc"
if ! grep -q 'void Chunk_Manager::relight_block_light_new_chunks' "$work/light_body.inc"; then echo 'Unable to extract live lighting code' >&2;exit 2;fi
"${CXX:-g++}" -std=c++20 -O2 -g ${CXXFLAGS:-} -I"$work" -I"$src/src" "$root/tests/resumable_light_bfs.cpp" -o "$work/check"
"$work/check"
