#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
src=${1:-$root}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 - "$src/src/world/lighting/Light_System.cpp" "$tmp/sky_recompute.inc" <<'PY2'
import sys,re,pathlib
s=pathlib.Path(sys.argv[1]).read_text()
a=s.index('void Light_System::recompute_sky_lighting(')
b=s.index('\n}',s.index('void Light_System::recompute_sky_lighting('))+2
s=s[a:b].replace('Light_System::','Chunk_Manager::').replace('owner.','').replace('std::as_const(owner).','').replace(', owner)',', *this)').replace(',owner)',',*this)')
pathlib.Path(sys.argv[2]).write_text(s+'\n')
PY2
"${CXX:-g++}" -std=c++20 -O2 -g ${CXXFLAGS:-} -I"$tmp" -I"$src/src" "$root/tests/sliced_direct_sky.cpp" -o "$tmp/test"
"$tmp/test"
