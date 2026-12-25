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
  "$tmp/logic_core.cpp" "$here/tests/copper_real_step.cpp" \
  "$source_root/src/entities/effects/Status_Effects.cpp" -o "$tmp/copper_test"
"$tmp/copper_test"
oc_check_copper_adapter "$source_root" "$tmp"
