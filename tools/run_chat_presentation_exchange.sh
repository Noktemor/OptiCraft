#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CPPFLAGS:-} ${CXXFLAGS:-} -I"$root/src" -I"$root/external/glad/include" "$root/tests/chat_presentation_exchange.cpp" -o "$tmp/test"
"$tmp/test"
