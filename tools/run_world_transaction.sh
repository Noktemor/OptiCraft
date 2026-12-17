#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 ${CXXFLAGS:-} -Wall -Wextra -I"$root/src" "$root/tests/world_transaction.cpp" -o "$tmp/test"
"$tmp/test" "$@"
