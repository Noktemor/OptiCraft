#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread -DNDEBUG ${CXXFLAGS:-} -I"$source_root/src" "$root/tests/frame_state_exchange.cpp" -o "$tmp/test"
timeout 20s "$tmp/test"
