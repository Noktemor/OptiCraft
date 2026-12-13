#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -I"$root/src" \
 "$root/tests/vulkan_graphics_world_executor.cpp" -o "$tmp/test"
timeout 30s "$tmp/test"
