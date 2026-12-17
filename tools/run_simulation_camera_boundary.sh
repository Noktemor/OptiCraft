#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -g -pthread ${CXXFLAGS:-} \
  -I"$root/tests/input_stubs" -I"$source_root/src" \
  "$root/tests/simulation_camera_boundary.cpp" \
  "$source_root/src/input/Input_Manager.cpp" "$source_root/src/core/game/Tick.cpp" \
  -o "$tmp/simulation_camera_boundary"
timeout 50s "$tmp/simulation_camera_boundary"
