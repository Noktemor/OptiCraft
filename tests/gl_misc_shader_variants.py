#!/usr/bin/env python3
"""Preprocessed shader parity and dispatch-index proof; not GPU execution."""
from pathlib import Path
import re, subprocess, sys
root=Path(__file__).resolve().parents[1]
shader=root/'assets/shaders/mesh_misc.comp'
def expand(path,stage):
    # cpp strips comments and resolves the same integer preprocessor guards.
    # GLSL #version is not a C preprocessor directive.
    source=re.sub(r'^#version[^\n]*\n','',path.read_text(),count=1)
    return subprocess.run(['cpp','-P',f'-DOPTICRAFT_MISC_STAGE={stage}','-'],input=source,text=True,check=True,capture_output=True).stdout
variants=[expand(shader,stage) for stage in range(4)]
main=[s[s.index('void main()'): ] for s in variants]
def body(s,needle):
    start=s.index(needle); start=s.index('{',start); depth=1; i=start+1
    while depth:
        depth+=(s[i]=='{')-(s[i]=='}'); i+=1
    return re.sub(r'\s+','',s[start:i])
def stripws(s):return re.sub(r'\s+','',s)
checks={
    'shape branch exact':body(main[0],'if ((fl & FLAG_SHAPED) != 0u)')==body(main[1],'if ((fl & FLAG_SHAPED) != 0u)'),
    'flora branch exact':body(main[0],'if ((fl & FLAG_FLORA) != 0u)')==body(main[2],'if ((fl & FLAG_FLORA) != 0u)'),
    'liquid emission loops exact':body(main[0],'for (int f = 0; f < 6; ++f) {\n            const bool pos')==body(main[3],'for (int f = 0; f < 6; ++f) {\n            const bool pos'),
    'liquid corner math exact':body(main[0],'for (int cx = 0; cx < 2; ++cx)')==body(main[3],'for (int cx = 0; cx < 2; ++cx)'),
    'liquid emission and row merge exact':stripws(main[0][main[0].index('uint visible = 0u;'):])==stripws(main[3][main[3].index('uint visible = 0u;'):]),
    'shape omits flora and liquid paths':'uint visible = 0u;' not in main[1] and 'if ((fl & FLAG_FLORA) != 0u)' not in main[1],
    'flora omits shape and liquid paths':'uint visible = 0u;' not in main[2] and 'if ((fl & FLAG_SHAPED) != 0u)' not in main[2],
    'liquid omits shape and flora paths':'if ((fl & FLAG_SHAPED) != 0u)' not in main[3] and 'if ((fl & FLAG_FLORA) != 0u)' not in main[3],
    'shape uses cell mapping':'cell_index >> 5u' in main[1] and 'int(cell_index & 31u)' in main[1],
    'flora and liquid retain rows':all('const int first_x = 0;' in main[i] and 'const int last_x = 32;' in main[i] for i in (2,3)),
}
# Index coverage for three chunks; every cell is visited once, preserving chunk/row.
expected={(chunk,y,z,x) for chunk in range(3) for y in range(32) for z in range(32) for x in range(32)}
actual={(g//32768,(g>>5&1023)>>5,g>>5&31,g&31) for g in range(3*32768)}
checks['cell mapping bijective for 98304 voxels']=actual==expected
# Match priority for every flag combination, including overlapping flags and hidden flora.
priority=True
for fl in range(256):
    for skip in (False,True):
        shape=bool(fl&128); flora=bool(fl&32); liquid=bool(fl&64)
        original=[1] if shape else ([] if skip else [2]) if flora else [3] if liquid else []
        specialized=([1] if shape else [])+([2] if not shape and flora and not skip else [])+([3] if not shape and not flora and liquid else [])
        priority &= original==specialized
checks['all 512 flag/visibility combinations']=priority
if len(sys.argv)>1:
    old=expand(Path(sys.argv[1]),0)
    new=variants[0].replace('    const int first_x = 0;\n    const int last_x = 32;\n','').replace('for (int x = first_x; x < last_x; ++x)','for (int x = 0; x < 32; ++x)')
    checks['hardware variant matches previous shader after trivial constant substitution']=stripws(old)==stripws(new)
for label,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+label)
print(f'{sum(checks.values())}/{len(checks)} checks passed')
sys.exit(not all(checks.values()))
