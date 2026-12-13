#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -I"$source_root/src" \
    "$root/tests/world_overlay_frame.cpp" -o "$tmp/world_overlay_frame"
timeout 50s "$tmp/world_overlay_frame"
