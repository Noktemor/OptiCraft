#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -I"$source_root/src" "$root/tests/entity_frame_exchange.cpp" -o "$tmp/entity_frame_exchange"
timeout 30s "$tmp/entity_frame_exchange"
