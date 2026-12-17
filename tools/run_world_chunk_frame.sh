#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -I"$source_root/src" \
    "$root/tests/world_chunk_frame_exchange.cpp" -o "$tmp/world_chunk_frame"
timeout 60s "$tmp/world_chunk_frame" "${@:2}"
python3 "$root/tests/world_chunk_frame_route.py" "$source_root"
