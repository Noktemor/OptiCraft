#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
"${CXX:-g++}" -std=c++20 -O1 ${CXXFLAGS:-} -I"$root/src" "$root/tests/portal_pet_transfer.cpp" -o "$bin"
"$bin"
