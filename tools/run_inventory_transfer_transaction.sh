#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_root=$(cd "${1:-$root}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++20 -O1 ${CPPFLAGS:-} ${CXXFLAGS:-} -I"$source_root/src" \
  "$root/tests/inventory_transfer_transaction.cpp" "$source_root/src/entities/player/Inventory.cpp" "$source_root/src/entities/effects/Status_Effects.cpp" -o "$tmp/test"
"$tmp/test"
