#!/usr/bin/env python3
"""Execute production coarse row builder and compare every bit to CPU occupancy.
Mesa EGL adapter, not Vulkan validation. Includes Stage29 full Count/Emit tests.
"""
import ctypes as C
from pathlib import Path
import runpy
import struct

s29=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage29_lod3.py')))
s27=s29['ns']; s16=s27['ns']; gl=s16['ns']
for name in ('buffer','use','dispatch','barrier','err','read','pack','V','FLAGS','idx','material','virtual','count'):
    globals()[name]=s29[name]
D=s27['D']; pos=s16['pos']; inside=s27['inside']
# Compile a test-only entry point that calls the actual shared row builder,
# bypassing greedy packing so a row-mask error cannot be hidden by merging.
shaders=gl['SHADERS']
text='''#version 450
layout(local_size_x=64) in;
'''+gl['expand'](shaders/'mesher_common.glsl')+'\n'+gl['expand'](shaders/'voxel_row_runs.glsl')+'''
void main(){
    uint job=gl_WorkGroupID.y,task=gl_WorkGroupID.x,lane=gl_LocalInvocationID.x;
    uint slot=slotIndices[job];
    if(slot==0xffffffffu)return;
    buildCoarseRows(slots[slot],task/32u,task%32u,job,lane);
    if(lane<32u)counts[(job*192u+task)*32u+lane]=rowLive[lane];
}
'''
sh=gl['create'](0x91B9); raw=C.c_char_p(gl['adapt'](text).encode())
gl['source'](sh,1,C.byref(raw),None);gl['compile_'](sh)
ok=gl['i']();gl['getsh'](sh,0x8B81,C.byref(ok))
if not ok.value:
    log=C.create_string_buffer(16384);gl['getlog'](sh,len(log),None,log);raise RuntimeError(log.value.decode())
prog=gl['newprog']();gl['attach'](prog,sh);gl['link'](prog);gl['getpr'](prog,0x8B82,C.byref(ok));assert ok.value

# Each face sees the same mixed-material neighbor, through independent page IDs.
# Reverse physical page placement relative to stable slots. Include an inactive job.
scenes=[(s29['sparse'],1561),(s27['random_cells'],537),(s29['special'],1561),(s27['cave'],1561)]
neighbor=[0 if (j%5)<3 else (2 if j%7==0 else 40000) for j in range(V)]
N=len(scenes);jobs=[2,0,0xffffffff,3,1];J=len(jobs);words=192*32;G=0x5a5a5a5a
storage=[neighbor]+[b for b,_ in reversed(scenes)]
table=b''.join(struct.pack('4I12i',(N-s)*16384,0,0,1,0,0,0,flags|32,*([N]*6),0,0) for s,(b,flags) in enumerate(scenes))
table+=struct.pack('4I12i',0,0,0,1,0,0,0,32,*([-1]*6),0,0)
fields=[(s29['virtual3'] if flags&1024 else virtual)(b)[0] for b,flags in scenes]
def reference(field):
    masks=[]
    for f,d in enumerate(D):
        for sl in range(32):
            for row in range(32):
                mask=0
                for col in range(32):
                    p=pos(f,sl,row,col);q=tuple(a+b for a,b in zip(p,d))
                    own=field[idx(p)];front=field[idx(q)] if inside(q) else neighbor[idx(tuple(x%32 for x in q))]
                    if FLAGS.get(own,0)&1 and not FLAGS.get(front,0)&2:mask|=1<<col
                masks.append(mask)
    return masks
refs=[reference(field) for field in fields]
for cached in (False,True):
    buffer(0,struct.pack(f'{len(storage)*V}H',*(v for b in storage for v in b)))
    buffer(1,table);result=buffer(2,pack([G]*(J*words+4)))
    buffer(3,bytes(16));buffer(4,pack(material));buffer(5,bytes(16*(N+1)))
    buffer(6,pack(jobs));buffer(7,bytes(J*16));buffer(8,bytes(4));buffer(9,bytes(4))
    buffer(10,pack([G]*(J*(1+4096)+4)))
    if cached:
        use(count);buffer(0,pack([0,J|0x80000000,0,1]),0x8A11);dispatch(8,J,1);barrier(0x2000|0x0200);assert err()==0
    use(prog);buffer(0,pack([0,J|(0x80000000 if cached else 0),0,0]),0x8A11)
    dispatch(192,J,1);barrier(0x2000|0x0200);assert err()==0
    out=read(result,J*words+4);assert out[-4:]==[G]*4
    for j,s in enumerate(jobs):
        expected=[G]*words if s==0xffffffff else refs[s]
        assert out[j*words:(j+1)*words]==expected,(cached,j,s)
    print(f'Stage30 EGL cached={cached}: {N*words} row masks match; inactive job and guards PASS',flush=True)
