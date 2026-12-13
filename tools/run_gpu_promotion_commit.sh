#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
TMP=$(mktemp -d);trap 'rm -rf "$TMP"' EXIT
${CXX:-g++} -std=c++20 -O2 -pthread ${CXXFLAGS:-} -Isrc tests/gpu_promotion_commit_inbox.cpp -o "$TMP/test"
"$TMP/test"
