#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
${CXX:-c++} -std=c++20 -O2 ${CXXFLAGS:-} -Isrc tests/gl_readback_contract.cpp -o "$bin"
"$bin"
python3 tests/gl_readback_recovery_routes.py
