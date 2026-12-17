#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_tree=${1:-$root}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$root/tests/legacy_sky_box.inc" "$work/legacy_sky_box.inc"
"${CXX:-g++}" -std=c++20 -O2 -g ${CXXFLAGS:-} -I"$work" -I"$root/src" \
    "$root/tests/cooperative_local_sky_light.cpp" -o "$work/test"
"$work/test"
