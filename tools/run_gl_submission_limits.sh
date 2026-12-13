#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
${CXX:-c++} -std=c++20 -O2 -Isrc tests/gl_submission_limits.cpp -o "$bin"
"$bin"
