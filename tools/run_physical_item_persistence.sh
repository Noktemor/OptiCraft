#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
# GLM and the other SDK include paths can be supplied through CXXFLAGS.
cd "$root"
"${CXX:-g++}" -std=c++20 -pthread -O1 -ffunction-sections -fdata-sections ${CXXFLAGS:-} \
  -Isrc -Iexternal/glad/include -Iexternal/opensimplex -Iexternal/stb -Iexternal/cgltf \
  tests/physical_item_persistence.cpp src/entities/items/Dropped_Item.cpp \
  src/world/crafting/Crop_Manager.cpp -Wl,--gc-sections ${LDFLAGS:-} -o "$tmp/test"
"$tmp/test"
