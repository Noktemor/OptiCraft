#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} -Isrc tests/gl_chunk_cache_inbox.cpp -o "$tmp/test"
"$tmp/test"
