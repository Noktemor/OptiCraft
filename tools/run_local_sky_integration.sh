#!/usr/bin/env bash
# Compile the actual local sky-light integration and helpers in source order.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
source_tree=${1:-$root}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 - "$source_tree/src/world/lighting/Light_System.cpp" "$work/local_sky_integration.inc" <<'PY'
import pathlib, re, sys
source=pathlib.Path(sys.argv[1]).read_text()
patterns=[r'^    int floor_div_chunk\(',r'^    struct Voxel_Cursor \{',r'^    struct Light_Dirty_Set \{',r'^    struct Light_Slice_Chunks \{',r'^    inline Voxel_Cursor cursor_at\(',r'^void Light_System::process_local_sky_light\(']
parts=[]
for pattern in patterns:
    matches=list(re.finditer(pattern,source,re.M))
    if len(matches)!=1: raise SystemExit(f'Expected one definition: {pattern}')
    m=matches[0]
    closing='    }' if source[m.start():].startswith('    ') else '}'
    end=re.search(r'^'+re.escape(closing)+r';?\s*$',source[m.end():],re.M)
    if not end: raise SystemExit(f'Missing closing brace: {pattern}')
    parts.append((m.start(),source[m.start():m.end()+end.end()]))
pathlib.Path(sys.argv[2]).write_text('\n\n'.join(body for _,body in sorted(parts)).replace('Light_System::','Chunk_Manager::').replace('owner.','').replace('at(owner,','at(*this,')+'\n')
PY
"${CXX:-g++}" -std=c++20 -O2 ${CXXFLAGS:-} -I"$work" -I"$root/src" "$root/tests/local_sky_integration.cpp" -o "$work/test"
"$work/test"
