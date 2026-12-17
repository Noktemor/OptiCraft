#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -g -pthread ${CXXFLAGS:-} \
  -I"$source_root/src" -I"$root/tests/input_stubs" \
  "$root/tests/simulation_ui_action_boundary.cpp" -o "$tmp/ui"
timeout 45s "$tmp/ui"
"${CXX:-g++}" -std=c++20 -O2 -g -pthread ${CXXFLAGS:-} \
  -I"$source_root/src" -I"$root/tests/input_stubs" \
  "$root/tests/mouse_delta_accumulation.cpp" \
  "$source_root/src/input/Input_Manager.cpp" -o "$tmp/mouse"
timeout 45s "$tmp/mouse"
