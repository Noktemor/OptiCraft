#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -I"$root/src" \
 "$root/tests/vulkan_prepared_chunk_cache.cpp" -o "$tmp/prepared_cache"
timeout 60s "$tmp/prepared_cache" "$@"
