#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread -ffunction-sections -fdata-sections ${CPPFLAGS:-} ${CXXFLAGS:-} -I"$root/src" -I"$root/external/glad/include" -I"$root/external/stb" -I"$root/external/cgltf" -I"$root/external/opensimplex" -I"$root/external/tracy/public" "$root/tests/minimap_frame.cpp" "$root/src/hud/Minimap.cpp" -Wl,--gc-sections -o "$tmp/test"
"$tmp/test"
