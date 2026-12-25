#!/usr/bin/env bash
# Ограниченный тестовый стенд: реальное тело Logic_Manager::step из заданного дерева.
# Передать корень предыдущей версии первым аргументом для сравнения до/после.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
source "$here/tools/copper_logic/prepare_fixture.sh"
oc_prepare_copper_fixture "$source_root" "$tmp"
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG ${CXXFLAGS:-} -I"$tmp" -I"$source_root/src" \
  "$tmp/logic_core.cpp" "$here/tests/copper_nc_dense_cleanup.cpp" -o "$tmp/copper_test"
for ((iteration=0;iteration<${OPTICRAFT_BENCH_REPEATS:-1};++iteration)); do
  "$tmp/copper_test"
done
oc_check_copper_adapter "$source_root" "$tmp"
