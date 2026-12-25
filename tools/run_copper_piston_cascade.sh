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
extra=()
if grep -q 'flush_piston_effects' "$source_root/src/world/logic/Logic_Manager.h"; then
  extra+=("-DOPTICRAFT_PISTON_EFFECTS")
fi
if grep -q 'nc_compaction_scanned_last_step' "$source_root/src/world/logic/Logic_Manager.h"; then
  extra+=("-DOPTICRAFT_NC_COMPACTION_V2")
fi
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG "${extra[@]}" ${CXXFLAGS:-} -I"$tmp" -I"$source_root/src" \
  "$tmp/logic_core.cpp" "${OPTICRAFT_PISTON_TEST:-$here/tests/copper_piston_cascade.cpp}" -o "$tmp/copper_test"
for ((iteration=0;iteration<${OPTICRAFT_BENCH_REPEATS:-1};++iteration)); do
  "$tmp/copper_test"
done
oc_check_copper_adapter "$source_root" "$tmp"
