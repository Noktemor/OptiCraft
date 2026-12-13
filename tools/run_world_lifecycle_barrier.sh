#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d); trap 'rm -rf "$build"' EXIT
read -r -a extra <<< "${CPPFLAGS:-}"
flags=(-std=c++20 -pthread -Isrc "${extra[@]}")
sources=(tests/world_lifecycle_barrier.cpp src/core/game/Tick.cpp)
"${CXX:-g++}" "${flags[@]}" -O2 "${sources[@]}" -o "$build/test"
timeout 20 "$build/test"
"${CXX:-g++}" "${flags[@]}" -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie "${sources[@]}" -o "$build/sanitizer"
timeout 20 "$build/sanitizer"
