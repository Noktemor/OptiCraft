#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
flags=(-std=c++20 -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -Isrc)
if [[ ${1:-} == --sanitize ]]; then flags+=(-O0 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie); fi
${CXX:-g++} "${flags[@]}" ${CPPFLAGS:-} tests/diagnostic_wal.cpp src/entities/player/Inventory.cpp -o "$tmp/wal"
"$tmp/wal"
${CXX:-g++} "${flags[@]}" ${CPPFLAGS:-} tests/portal_destination_preparation.cpp -o "$tmp/portal"
"$tmp/portal"
