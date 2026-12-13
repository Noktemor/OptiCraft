#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
python3 - "$root" "$tmp/parity.cpp" <<'PY'
import sys
from pathlib import Path
root=Path(sys.argv[1]);dest=Path(sys.argv[2]);src=root/'src'
a=(src/'mobs/Mobs_Update.cpp').read_text()
b=(src/'mobs/village/Village_System.cpp').read_text()
new_mob=a[a.index('void Mobs_Update::render('):a.index('\nvoid Mobs_Update::damage_environment(',a.index('void Mobs_Update::render('))]
new_village=b[b.index('void Village_System::render('):b.index('\nfloat Village_System::aim(',b.index('void Village_System::render('))]
dest.write_text((root/'tests/mob_render_parity_fixture_prefix.h').read_text()+'\n'
  +(root/'tests/mob_render_baseline.inc').read_text()+'\n'
  +new_mob.replace('Mobs_Update::render','Modern_Mobs_Update::render')+'\n'
  +(root/'tests/village_render_baseline.inc').read_text()+'\n'
  +new_village.replace('Village_System::render','Modern_Village_System::render')+'\n'
  +(root/'tests/mob_render_parity_fixture_suffix.h').read_text())
PY
"${CXX:-g++}" -std=c++20 -O2 -pthread ${CXXFLAGS:-} "$tmp/parity.cpp" -o "$tmp/parity"
timeout 40s "$tmp/parity"
