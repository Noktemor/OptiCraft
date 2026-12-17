#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d /tmp/opticraft-gl-model-owner.XXXXXX)
trap 'rm -rf "$work"' EXIT
${CC:-gcc} -O2 -Iexternal/glad/include -c external/glad/src/gl.c -o "$work/gl.o"
${CXX:-g++} -std=c++20 -O2 -pthread -Isrc -Iexternal/glad/include -Iexternal/stb -Iexternal/cgltf \
    ${CPPFLAGS:-} ${CXXFLAGS:-} tests/gl_model_owner.cpp src/mobs/Mob_Model.cpp src/rendering/atlas/Texture.cpp "$work/gl.o" -ldl -o "$work/test"
"$work/test"
