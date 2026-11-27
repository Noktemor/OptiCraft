#!/usr/bin/env python3
"""Stage181: Mesa executes real GPU 2-way audit (delta vs CPU parity)."""
import ctypes as C
import random
import struct
import test_vulkan_stage90_93_climate as gl
PROGRAM=gl.program('worldgen_village_snapshot_audit.comp',b'')
TARGET=0x90D2
fetch=gl.gl('glGetBufferSubData',None,[gl.u,gl.ssize,gl.ssize,C.c_void_p])
destroy=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
N=24576

def diff(a,b):
    ix=[i for i,(x,y) in enumerate(zip(a,b)) if x!=y]
    return (len(ix),min(ix,default=0xffffffff),sum(i<16384 for i in ix),sum(i>=16384 for i in ix))

def footprint(a,b):
    faces=layers=ids=metas=halo=0
    for idx,(before,after) in enumerate(zip(a,b)):
        if before==after:continue
        n=2 if idx<16384 else 4
        base=idx*2 if idx<16384 else (idx-16384)*4
        for bit in range(n):
            width=16 if idx<16384 else 8
            mask=(1<<width)-1
            if ((before>>(bit*width))&mask)==((after>>(bit*width))&mask):continue
            pos=base+bit;x=pos&31;z=(pos>>5)&31;y=pos>>10
            faces|=(1 if x==0 else 0)|(2 if x==31 else 0)|\
                   (4 if y==0 else 0)|(8 if y==31 else 0)|\
                   (16 if z==0 else 0)|(32 if z==31 else 0)
            layers|=1<<y
            halo|=(1 if x<15 else 0)|(2 if x>=17 else 0)|\
                  (4 if y<15 else 0)|(8 if y>=17 else 0)|\
                  (16 if z<15 else 0)|(32 if z>=17 else 0)
            if idx<16384:ids+=1
            else:metas+=1
    return faces,ids,metas,layers,halo

def run(changed,wrong):
    rnd=random.Random(181)
    source=[rnd.getrandbits(32) for _ in range(N)]
    gpu=source.copy()
    for i in changed:gpu[i]^=0xa19f72cf
    cpu=gpu.copy()
    for i in wrong:cpu[i]^=0x31f1c2d5
    buffers=[gl.buffer(slot,struct.pack(f'<{N}I',*data))
             for slot,data in enumerate((source,gpu,cpu))]
    buffers.append(gl.buffer(3,struct.pack('<13I',0,0xffffffff,0,0,0,0xffffffff,0,0,0,0,0,0,0)))
    gl.use(PROGRAM);gl.dispatch(96,1,1);gl.barrier(0x2000|0x0200)
    gl.bind(TARGET,buffers[-1]);raw=C.create_string_buffer(52)
    fetch(TARGET,0,52,raw)
    result=struct.unpack('<13I',raw.raw)
    expected=diff(source,gpu)+diff(cpu,gpu)+footprint(source,gpu)
    assert result==expected,(result,expected)
    assert gl.err()==0
    for b in buffers:destroy(1,C.byref(b))
    print('Stage181: edited',len(changed),'GPU/CPU mismatches',len(wrong),'PASS')

for a,b in [((),()),((0,),()),((16384,24575),()),((0,16383,16384,24575),(16384,)),((0,31,512,16383,16384,24575),(0,)),
            (tuple(range(0,N,23)),()),(tuple(range(0,N,29)),tuple(range(0,N,31)))]:
    run(a,b)
print('Stage181: exact GPU modification + independent CPU-oracle audit PASS')
