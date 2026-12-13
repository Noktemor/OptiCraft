#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d); trap 'rm -rf "$build"' EXIT
# Set CPPFLAGS=-I/path/to/glm if GLM is not in a standard include directory.
read -r -a extra <<< "${CPPFLAGS:-}"
flags=(-std=c++20 -pthread -Isrc "${extra[@]}")
sources=(tests/gameplay_step_boundary.cpp src/entities/player/Camera.cpp src/core/game/Tick.cpp)
"${CXX:-g++}" "${flags[@]}" -O2 "${sources[@]}" -o "$build/test"
"$build/test"
"${CXX:-g++}" "${flags[@]}" -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie "${sources[@]}" -o "$build/sanitizer"
"$build/sanitizer"
python3 tests/gameplay_step_routes.py
