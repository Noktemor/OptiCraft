#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -pthread -Isrc tests/minimap_gpu_inbox.cpp -o "$bin"
timeout 30 "$bin"
