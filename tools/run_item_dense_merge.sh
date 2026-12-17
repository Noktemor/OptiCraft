#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -Isrc -Iexternal/glad/include -Iexternal/opensimplex -Iexternal/stb -Iexternal/cgltf tests/item_dense_merge.cpp ${LDFLAGS:-} -o "$tmp/test"
"$tmp/test" "$@"
