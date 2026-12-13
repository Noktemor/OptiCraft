#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
# Compile the exact geometry functions from the current project alongside
# the original pre-change body, using minimal math/world stubs.
python3 - "$root" "$tmp/mesh.cpp" <<'PY'
import pathlib,sys
root=pathlib.Path(sys.argv[1]);dst=pathlib.Path(sys.argv[2])
s=(root/'src/entities/items/Dropped_Item.cpp').read_text()
helper=s[s.index('namespace {'):s.index('Item_Stack roll_block_drop')]
first=s.index('Dropped_Item_Manager::Visual_Snapshot Dropped_Item_Manager::capture_visual(')
last=s.index('void Dropped_Item_Manager::stage_piston_entities',first)
functions=s[first:last]
parts=[(root/'tests/entity_mesh_fixture_prefix.h').read_text(),helper,
       (root/'tests/entity_mesh_baseline.inc').read_text(),functions,
       (root/'tests/entity_mesh_fixture_suffix.h').read_text()]
dst.write_text('\n'.join(parts))
PY
"${CXX:-g++}" -std=c++20 -O2 -I"$root/src" ${CXXFLAGS:-} "$tmp/mesh.cpp" -o "$tmp/mesh_parity"
timeout 30s "$tmp/mesh_parity"
