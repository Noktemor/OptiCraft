#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -std=c11 -O1 ${CPPFLAGS:-} ${CFLAGS:-} -c external/opensimplex/OpenSimplex2S.c -o "$tmp/noise.o"
"${CXX:-g++}" -std=c++20 -O1 -pthread -ffunction-sections -fdata-sections ${CPPFLAGS:-} ${CXXFLAGS:-} \
 -Isrc -Iexternal/glad/include -Iexternal/stb -Iexternal/cgltf -Iexternal/opensimplex -Iexternal/tracy/public \
 tests/gl_mesh_frame.cpp src/world/chunks/Chunk.cpp "$tmp/noise.o" -Wl,--gc-sections -o "$tmp/test"
"$tmp/test"
