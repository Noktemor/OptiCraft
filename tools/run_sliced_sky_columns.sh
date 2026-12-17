#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
src=${1:-$root}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -g ${CXXFLAGS:-} -I"$src/src" "$root/tests/sliced_sky_columns.cpp" -o "$tmp/test"
"$tmp/test"
