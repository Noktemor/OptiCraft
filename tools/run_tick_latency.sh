#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG ${CXXFLAGS:-} -pthread -I"$root/src" "$here/tests/tick_latency.cpp" "$root/src/core/game/Tick.cpp" -o "$tmp/test"
"$tmp/test"
