#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -g -DNDEBUG -pthread ${CXXFLAGS:-} \
    -I"$source_root/src" "$root/tests/simulation_command_inbox.cpp" \
    "$source_root/src/core/game/Tick.cpp" -o "$tmp/test"
timeout 30s "$tmp/test"
