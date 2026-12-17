#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d);trap 'rm -rf "$work"' EXIT
python3 - "$root/src/world/lighting/Light_System.cpp" "$work/initial_sky_integration.inc" <<'PY'
import pathlib,re,sys
s=pathlib.Path(sys.argv[1]).read_text()
patterns=[r'^    int floor_div_chunk\(',r'^    inline uint64_t sunlight_column_key\(',r'^    Initial_Sky_Cache::Context initial_sky_context\(',r'^    std::span<const bool> sky_optics\(',r'^Initial_Sky_Cache::Snapshot Light_System::make_initial_sky_cache\(',r'^    void Light_System::init_chunk_sky_light\(',r'^void Light_System::initialize_worker_light\(',r'^void Light_System::install_saved_roofs\(',r'^bool Light_System::adopt_resolved_arrival\(',r'^std::optional<Resolved_Sky_Proof::Digest> Light_System::live_sky_dependency\(',r'^std::optional<Resolved_Sky_Proof::Digest> Light_System::current_sky_proof\(',r'^bool Light_System::adopt_resolved_sky_arrival\(',r'^bool Light_System::keep_resolved_sky_for_direct_pass\(',r'^void Light_System::refresh_sunlight_height_column\(',r'^void Light_System::refresh_sunlight_height_cell\(',r'^void Light_System::remember_evicted_roof\(',r'^void Light_System::discard_evicted_roof\(']
parts=[]
for p in patterns:
    m=list(re.finditer(p,s,re.M));assert len(m)==1,p
    start=m[0].start();i=s.index('{',start);depth=1;j=i+1
    while depth:
        if s[j]=='{':depth+=1
        elif s[j]=='}':depth-=1
        j+=1
    parts.append(s[start:j])
pathlib.Path(sys.argv[2]).write_text('\n\n'.join(parts)+'\n')
PY
"${CXX:-g++}" -std=c++20 -O2 ${CXXFLAGS:-} -I"$work" -I"$root/src" "$root/tests/initial_sky_integration.cpp" -o "$work/test"
"$work/test"
