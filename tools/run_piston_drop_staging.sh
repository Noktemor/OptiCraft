#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# Real Dropped_Item_Manager, with a minimal block registry; unused gameplay
# methods discarded at link time. GLM must be installed or passed in CPPFLAGS.
"${CXX:-g++}" -std=c++20 -O1 -ffunction-sections -fdata-sections ${CPPFLAGS:-} ${CXXFLAGS:-} \
 -I src -I external/glad/include -I external/stb -I external/cgltf -I external/opensimplex \
 src/entities/items/Dropped_Item.cpp tests/piston_drop_staging.cpp -Wl,--gc-sections -o "$tmp/test"
"$tmp/test"
