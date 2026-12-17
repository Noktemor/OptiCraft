#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d);trap 'rm -rf "$work"' EXIT
python3 - "$root/src/world/chunks/Chunk.h" "$work/sky_mutations.inc" <<'PY'
import pathlib,sys
s=pathlib.Path(sys.argv[1]).read_text(); out=[]
for key in ('bool set_all_sky_light(', 'bool replace_direct_sky(', 'void set_sky_light('):
    start=s.index(key); i=s.index('{',start); j=i+1; depth=1
    while depth:
        depth+=(s[j]=='{')-(s[j]=='}');j+=1
    out.append(s[start:j])
pathlib.Path(sys.argv[2]).write_text('\n'.join(out))
PY
"${CXX:-g++}" -std=c++20 -O2 ${CXXFLAGS:-} -I"$work" -I"$root/src" "$root/tests/light_cpu_authority.cpp" -o "$work/test"
"$work/test"
