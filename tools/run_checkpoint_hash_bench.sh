#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/world"
printf '{}\n' > "$tmp/world/world.json"
# 128 MiB non-sparse file, warm filesystem cache; not a hardware disk benchmark.
dd if=/dev/zero of="$tmp/world/Terra.region" bs=1M count=128 status=none
"${CXX:-g++}" -std=c++20 -O2 -I"${1:-$root/src}" -I"$root/src" "$root/tests/checkpoint_hash_bench.cpp" -o "$tmp/bench"
"$tmp/bench" "$tmp/world"
