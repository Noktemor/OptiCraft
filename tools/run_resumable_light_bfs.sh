#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
src=${1:-$root}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 - "$src/src/world/lighting/Light_System.cpp" "$work/light_body.inc" <<'PY2'
import sys,re,pathlib
s=pathlib.Path(sys.argv[1]).read_text()
a=s.index('void Light_System::relight_block_light_new_chunks(')
b=s.index('\n}',s.index('void Light_System::relight_block_light_new_chunks('))+2
s=s[a:b].replace('Light_System::','Chunk_Manager::').replace('owner.','').replace('std::as_const(owner).','').replace(', owner)',', *this)').replace(',owner)',',*this)')
pathlib.Path(sys.argv[2]).write_text(s+'\n')
PY2
"${CXX:-g++}" -std=c++20 -O2 -g ${CXXFLAGS:-} -I"$work" -I"$src/src" "$root/tests/resumable_light_bfs.cpp" -o "$work/check"
"$work/check"
