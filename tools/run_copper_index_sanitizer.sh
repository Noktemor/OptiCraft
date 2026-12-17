#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O1 -g -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$root/src" "$root/tests/copper_resident_index_sanitizer.cpp" -o "$tmp/test"
"$tmp/test"
