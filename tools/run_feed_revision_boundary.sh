#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -I"$root/tests/vulkan_source_stubs" -I"$root/src" "$root/tests/feed_revision_boundary.cpp" -o "$tmp/test"
timeout 30s "$tmp/test"
