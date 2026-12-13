#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d); trap 'rm -rf "$build"' EXIT
"${CXX:-g++}" -std=c++20 -pthread -O2 ${CPPFLAGS:-} ${CXXFLAGS:-} -Isrc tests/render_frame_bundle.cpp -o "$build/test"
"${CXX:-g++}" -std=c++20 -pthread -O2 ${CPPFLAGS:-} ${CXXFLAGS:-} -Isrc tests/render_frame_world_identity.cpp -o "$build/world_identity"
"$build/world_identity"
"$build/test"
"${CXX:-g++}" -std=c++20 -pthread -O2 ${CPPFLAGS:-} ${CXXFLAGS:-} -Isrc tests/render_frame_world_identity.cpp -o "$build/world_identity"
"$build/world_identity"
