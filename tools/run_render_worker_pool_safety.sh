#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG -pthread ${CXXFLAGS:-} \
    -I"$source_root/src" "$here/tests/render_worker_pool_safety.cpp" -o "$tmp/pool"
for mode in basic nested concurrent exceptions benchmark; do
    echo "SCENARIO $mode"
    timeout 8s "$tmp/pool" "$mode"
done
