#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_tree=${1:-$root}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
awk '/^void Chunk_Manager::relight_sky_light_box\(/ {copy=1} copy && /^void Chunk_Manager::add_light_source\(/ {exit} copy {print}' \
    "$source_tree/src/world/chunks/Chunk_Manager.cpp" > "$work/legacy_sky_box.inc"
grep -q 'void Chunk_Manager::relight_sky_light_box' "$work/legacy_sky_box.inc" || { echo 'legacy relight missing'; exit 2; }
"${CXX:-g++}" -std=c++20 -O2 -g ${CXXFLAGS:-} -I"$work" -I"$root/src" \
    "$root/tests/cooperative_local_sky_light.cpp" -o "$work/test"
"$work/test"
