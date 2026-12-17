#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
flags=(-std=c++20 -pthread -Itests/input_stubs -Isrc -Iexternal/tracy/public)
for test in input_owner_boundary simulation_input_boundary simulation_camera_boundary mouse_delta_accumulation; do
    "${CXX:-g++}" "${flags[@]}" -O2 "tests/$test.cpp" src/input/Input_Manager.cpp src/core/game/Tick.cpp -o "$build/$test"
    "$build/$test"
done
"${CXX:-g++}" "${flags[@]}" -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie tests/input_owner_boundary.cpp src/input/Input_Manager.cpp -o "$build/sanitizer"
"$build/sanitizer"
python3 tests/simulation_camera_route.py
