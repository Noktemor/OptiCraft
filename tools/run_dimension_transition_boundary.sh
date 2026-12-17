#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
flags=(-std=c++20 -O2 -pthread -Isrc)
if [[ ${1:-} == --sanitize ]]; then flags+=(-O0 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie); fi
${CXX:-g++} "${flags[@]}" ${CPPFLAGS:-} tests/dimension_transition_boundary.cpp src/core/game/Tick.cpp -o "$tmp/test"
"$tmp/test"
