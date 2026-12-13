#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
CXX=${CXX:-g++}
BIN=$(mktemp /tmp/oc_gpu_claim_publication.XXXXXX)
trap 'rm -f "$BIN"' EXIT
$CXX -std=c++20 -O2 -pthread -Isrc ${CXXFLAGS:-} tests/gpu_claim_publication.cpp -o "$BIN"
"$BIN"
