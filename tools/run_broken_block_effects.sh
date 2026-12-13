#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O1 -ffunction-sections -fdata-sections ${CPPFLAGS:-} ${CXXFLAGS:-} \
 -I src -I external/glad/include -I external/stb -I external/cgltf -I external/opensimplex \
 src/entities/items/Dropped_Item.cpp tests/broken_block_effects.cpp -Wl,--gc-sections -o "$tmp/test"
"$tmp/test"
