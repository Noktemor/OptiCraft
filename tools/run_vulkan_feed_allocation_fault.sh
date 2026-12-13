#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread -I"$root/tests/vulkan_source_stubs" -I"$source_root/src" "$root/tests/vulkan_feed_allocation_fault.cpp" -o "$tmp/test"
timeout 30s "$tmp/test"
