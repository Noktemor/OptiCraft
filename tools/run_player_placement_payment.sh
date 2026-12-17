#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
mode=1
if ! grep -q 'use_selected_after_commit' "$source_root/src/entities/player/Inventory.h"; then mode=0; fi
"${CXX:-g++}" -std=c++20 -O1 ${CPPFLAGS:-} ${CXXFLAGS:-} -DNEW_PLACEMENT="$mode" -I"$source_root/src" \
  "$root/tests/player_placement_payment.cpp" "$source_root/src/entities/player/Inventory.cpp" "$source_root/src/entities/effects/Status_Effects.cpp" -o "$tmp/test"
"$tmp/test"
