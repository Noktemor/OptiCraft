#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=${1:-$root/src}; if [[ $# -gt 0 ]]; then shift; fi
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
flags=(); if [[ $(uname -s) == Linux ]]; then flags+=(-DOPTICRAFT_TEST_WRAP_FSYNC -Wl,--wrap=fsync); fi
"${CXX:-g++}" -std=c++20 -O2 ${CXXFLAGS:-} "${flags[@]}" -I"$source_root" -I"$root/src" "$root/tests/world_checkpoint_reuse.cpp" -o "$tmp/test"
"$tmp/test" "$@"
