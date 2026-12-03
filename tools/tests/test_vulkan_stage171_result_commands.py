#!/usr/bin/env python3
"""Stage171: execute actual three GPU compaction GLSL kernels on Mesa/EGL.
Only the push-constant syntax is adapted to OpenGL. Compare stable order,
counts, empty results and buffer guard with a CPU reference. Not Vulkan WSI.
"""
import ctypes as C
import random
import struct
import test_vulkan_stage90_93_climate as gl

CAPACITY=128
SLOTS=477
SENTINEL=0x4B3A2C1D
RNG=random.Random(171)
count_program=gl.program('worldgen_village_result_count.comp',b'uniform uint capacity;')
offset_program=gl.program('worldgen_village_result_offsets.comp',b'uniform uint capacity;')
emit_program=gl.program('worldgen_village_result_emit.comp',b'uniform uint capacity;')
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u])
delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])

def pack_ints(values):
    return struct.pack('<%di'%len(values),*values)

def read_u32(buf,count):
    value=(C.c_uint*count)()
    gl.bind(0x90D2,buf)
    gl.getsub(0x90D2,0,C.sizeof(value),value)
    return list(value)

def bind(sources):
    for i,b in enumerate(sources):gl.bbase(0x90D2,i,b)

def run_case(active,density):
    results=[0]*(CAPACITY*SLOTS*4)
    expected=[]
    for site in range(active):
        for slot in range(SLOTS):
            if RNG.random()>=density:continue
            cmd=(site*13+slot,70+(slot%5),site*19-slot,1 if slot<437 else 2+slot%13)
            results[(site*SLOTS+slot)*4:(site*SLOTS+slot)*4+4]=cmd
            expected.append(cmd)
    wordCount=len(expected)
    guard=pack_ints([SENTINEL]*16)
    src=gl.buffer(0,pack_ints(results))
    compact=gl.buffer(1,struct.pack('<4I',active,active,0,0))
    counts=gl.buffer(2,bytes(CAPACITY*4)+guard)
    bind([src,compact,counts]);gl.use(count_program)
    u1ui(gl.loc(count_program,b'capacity'),CAPACITY)
    gl.dispatch(1,CAPACITY,1);gl.barrier(0x2000|0x0200)
    assert gl.err()==0
    data=read_u32(counts,CAPACITY+16)
    assert sum(data[:CAPACITY])==wordCount and data[-16:]==[SENTINEL]*16
    offsets=gl.buffer(1,bytes(CAPACITY*4)+guard)
    summary=gl.buffer(2,bytes(16)+guard)
    flags=gl.buffer(4,bytes(4)+guard)
    bind([counts,offsets,summary,compact,flags]);gl.use(offset_program)
    u1ui(gl.loc(offset_program,b'capacity'),CAPACITY)
    gl.dispatch(1,1,1);gl.barrier(0x2000|0x0200)
    assert gl.err()==0
    stat=read_u32(summary,20)
    assert stat[:4]==[wordCount,active,0,0] and stat[4:]==[SENTINEL]*16,stat
    assert read_u32(flags,17)==[0]+[SENTINEL]*16
    output=gl.buffer(3,bytes(CAPACITY*SLOTS*16)+guard)
    bind([src,compact,offsets,output]);gl.use(emit_program)
    u1ui(gl.loc(emit_program,b'capacity'),CAPACITY)
    gl.dispatch(1,CAPACITY,1);gl.barrier(0x2000|0x0200)
    assert gl.err()==0
    out=read_u32(output,CAPACITY*SLOTS*4+16)
    expectedWords=[v&0xffffffff for command in expected for v in command]
    assert out[:wordCount*4]==expectedWords,(active,density,wordCount)
    assert out[-16:]==[SENTINEL]*16
    for buffer in [src,compact,counts,offsets,summary,flags,output]:delete(1,C.byref(buffer))
    return wordCount

allCommands=0
for active,density in [(0,0),(1,0),(1,1),(7,0.25),(31,0.08),(64,0.52),(128,0.12),(128,1)]:
    n=run_case(active,density);allCommands+=n
    print(f'Stage171 siteCount={active:3}, density={density:.2f}, ordered commands={n:6} PASS')
print(f'Stage171: all 3 real GLSL kernels, {allCommands} output commands, exact CPU stable order and bounds PASS')
