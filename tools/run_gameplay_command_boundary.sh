#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d); trap 'rm -rf "$build"' EXIT
flags=(-std=c++20 -pthread -Isrc)
"${CXX:-g++}" "${flags[@]}" -O2 tests/gameplay_command_boundary.cpp -o "$build/test"
"$build/test"
"${CXX:-g++}" "${flags[@]}" -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie tests/gameplay_command_boundary.cpp -o "$build/sanitizer"
"$build/sanitizer"
python3 tests/gameplay_command_routes.py
