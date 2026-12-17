#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O1 ${CPPFLAGS:-} ${CXXFLAGS:-} -I"$root/src" -ffunction-sections -fdata-sections "$root/tests/world_replay.cpp" "$root/src/entities/player/Inventory.cpp" -Wl,--gc-sections -o "$tmp/test"
"$tmp/test"
