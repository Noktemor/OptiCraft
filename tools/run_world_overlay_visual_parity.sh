#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -I"$root/tests/overlay_stubs" -I"$root/src" \
  "$root/tests/world_overlay_visual_parity.cpp" -o "$tmp/parity"
timeout 40s "$tmp/parity"
