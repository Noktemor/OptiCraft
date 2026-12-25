#!/usr/bin/env bash
set -euo pipefail
src=$(cd "${1:?Supply the OptiCraft source directory}" && pwd)
cd "$(dirname "$0")"
python3 prepare.py
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# Use the same Chunk_Manager boundary stub and real GLM and source cut as the built-in test.
export tmp
source_root=$src
if [[ -f "$src/tools/copper_logic/prepare_fixture.sh" ]]; then
  source "$src/tools/copper_logic/prepare_fixture.sh"
  oc_prepare_copper_fixture "$src" "$tmp"
else
  # Old archive versions predate the shared fixture helper.
  sed -n '/^mkdir -p /,/^  ".*logic_core.cpp"$/p' "$src/tools/run_copper_resident.sh" | sed '/^"\${CXX:-g++}"/,$d' > "$tmp/stubs"
  source "$tmp/stubs"
fi
sed '/^#include "copper_circuits.inl"/,$d' "$src/tests/copper_real_step.cpp" >"$tmp/runner.cpp"
cat cmp.cpp >>"$tmp/runner.cpp"
phase_flags=()
if grep -q "enum class Command_Edit_Phase" "$src/src/world/logic/Logic_Manager.h"; then
  phase_flags+=(-DOPTICRAFT_REPLAY_COMMAND_PHASE=1)
elif [[ "${2:-}" == --owner-input ]];then
  echo "This historical source has no separate owner-input phase" >&2; exit 2
fi
g++ "${phase_flags[@]}" -I"$tmp" -I"$src/src" -std=c++20 -DNDEBUG -O0 "$tmp/runner.cpp" "$tmp/logic_core.cpp" "$src/src/entities/effects/Status_Effects.cpp" -o "$tmp/sim"
if [[ "${2:-}" == --owner-input ]];then
  "$tmp/sim" --owner-input >opti-owner.log
else
  "$tmp/sim" >opti.log
fi
