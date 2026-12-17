#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -I"$root/src" "$root/tests/presentation_frame.cpp" "$root/src/entities/player/Camera.cpp" -o "$tmp/test"
"$tmp/test"
