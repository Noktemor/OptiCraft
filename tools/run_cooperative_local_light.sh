#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_tree=${1:-$root}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
awk '/^void Chunk_Manager::relight_block_light_box\(/ {copy=1} copy && /^void Chunk_Manager::relight_block_light_new_chunks\(/ {exit} copy {print}' "$source_tree/src/world/chunks/Chunk_Manager.cpp" > "$work/light_box.inc"
if ! grep -q 'void Chunk_Manager::relight_block_light_box' "$work/light_box.inc"; then echo 'Cannot extract legacy relight body' >&2;exit 2;fi
"${CXX:-g++}" -std=c++20 -O2 -g ${CXXFLAGS:-} -I"$work" -I"$root/src" "$root/tests/cooperative_local_block_light.cpp" -o "$work/test"
"$work/test"
