#!/usr/bin/env bash
# Real queue and selection bodies; heightmap and BFS are replaced by a recording adapter.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 - "$root/src/world/lighting/Light_System.cpp" "$tmp/sky_body.inc" <<'PY2'
import sys,re,pathlib
s=pathlib.Path(sys.argv[1]).read_text()
a=s.index('void Light_System::queue_sunlight_edit(')
b=s.index('\n}',s.index('void Light_System::process_pending_sky_edits('))+2
s=s[a:b].replace('Light_System::','Chunk_Manager::').replace('owner.','').replace('std::as_const(owner).','').replace(', owner)',', *this)').replace(',owner)',',*this)')
pathlib.Path(sys.argv[2]).write_text(s+'\n')
PY2
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG ${CXXFLAGS:-} -I"$tmp" -I"$root/src" "$here/tests/resident_sky_edits.cpp" -o "$tmp/test"
"$tmp/test"
