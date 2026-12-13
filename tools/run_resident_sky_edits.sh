#!/usr/bin/env bash
# Real queue and selection bodies; heightmap and BFS are replaced by a recording adapter.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
awk '/^void Chunk_Manager::queue_sunlight_edit\(/{p=1} /^void Chunk_Manager::process_local_sky_light\(/{p=0} p' "$root/src/world/chunks/Chunk_Manager.cpp" > "$tmp/sky_body.inc"
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG ${CXXFLAGS:-} -I"$tmp" -I"$root/src" "$here/tests/resident_sky_edits.cpp" -o "$tmp/test"
"$tmp/test"
