#!/usr/bin/env bash
set -euo pipefail
src=$(cd "${1:?Supply the OptiCraft 0.14.23 source directory}" && pwd)
cd "$(dirname "$0")"
python3 prepare.py
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# Use the same GLM and Chunk_Manager stubs and source cut as the built-in test.
export tmp
source_root=$src
sed -n '/^mkdir -p /,/^  ".*logic_core.cpp"$/p' "$src/tools/run_copper_resident.sh" | sed '/^"\${CXX:-g++}"/,$d' > "$tmp/stubs"
source "$tmp/stubs"
sed '/^#include "copper_circuits.inl"/,$d' "$src/tests/copper_real_step.cpp" >"$tmp/runner.cpp"
cat cmp.cpp >>"$tmp/runner.cpp"
g++ -I"$tmp" -I"$src/src" -std=c++20 -DNDEBUG -O0 "$tmp/runner.cpp" "$tmp/logic_core.cpp" "$src/src/entities/effects/Status_Effects.cpp" -o "$tmp/sim"
"$tmp/sim" >opti.log
