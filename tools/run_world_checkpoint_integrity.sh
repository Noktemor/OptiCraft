#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 ${CXXFLAGS:-} -I"${1:-$root/src}" -I"$root/src" "$root/tests/world_checkpoint_integrity.cpp" -o "$tmp/test"
"$tmp/test"
