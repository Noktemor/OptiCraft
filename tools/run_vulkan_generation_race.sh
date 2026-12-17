#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} \
 -I"$root/tests/vulkan_source_stubs" -I"$source_root/src" \
 "$root/tests/vulkan_generation_race.cpp" -o "$tmp/race"
timeout 15s "$tmp/race"
