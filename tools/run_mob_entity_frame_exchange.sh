#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
cache=$(mktemp -d);trap 'rm -rf "$cache"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} \
    -I"$source_root/src" "$root/tests/mob_entity_frame_exchange.cpp" -o "$cache/mob_frame"
timeout 40s "$cache/mob_frame"
