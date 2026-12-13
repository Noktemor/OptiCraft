#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bin=$(mktemp /tmp/opticraft-gl-mob-frame.XXXXXX)
trap 'rm -f "$bin"' EXIT
# CPPFLAGS may specify GLM and other dependency include directories.
${CXX:-g++} -std=c++20 -O2 -pthread -ffunction-sections -fdata-sections \
  -Isrc -Iexternal/glad/include -Iexternal/tracy/public -Iexternal/opensimplex \
  ${CPPFLAGS:-} ${CXXFLAGS:-} tests/gl_mob_frame.cpp src/mobs/Mob.cpp src/entities/player/Player_Model.cpp \
  external/glad/src/gl.c -Wl,--gc-sections -o "$bin"
"$bin"
