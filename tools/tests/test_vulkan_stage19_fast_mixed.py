#!/usr/bin/env python3
"""Real misc compute shader in adapted Mesa EGL GLSL, not Vulkan validation.
Compare exact legacy Count/Emit with bounded direct Emit, including overflow,
split Y dispatch and stable-slot/job-index mismatch. Guard all reserved ranges.
"""
import runpy
import struct
import ctypes as C
from pathlib import Path
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
for key in ('buffer','use','bind','getsub','dispatch','barrier','err','u','i','shader','newprog','attach','link','getpr','SHADERS'):
    globals()[key]=ns[key]
def program(name):
    p=newprog();attach(p,shader(SHADERS/name));link(p)
    ok=i();getpr(p,0x8B82,C.byref(ok));assert ok.value,name
    return p
count=program('voxel_misc_count.comp');emit=program('voxel_misc_emit.comp')
def words(w):return struct.pack(f'{len(w)}I',*w)
def read(b,n):
    data=(u*n)();bind(0x90D2,b);getsub(0x90D2,0,n*4,data);return list(data)
N=32768;guard=0x5a5a5a5a;U=0xffffffff
# glass/leaf alpha, flora, fluid, simple half-height shape, opaque cube
flags=[0,2,4,8,16,33]
materials=[v for j,f in enumerate(flags) for v in (0,0,int(j==4),f)]
materials+= [0]*(65536*4-len(materials))
shape=[0]*(33*256*2);shape[256*2:256*2+2]=[0,1]
box=[0,64|(32<<7)|(64<<14)]
def idx(x,y,z):return y*1024+z*32+x
scenes=[[0]*N for _ in range(5)];metas=[bytearray(N) for _ in scenes]
# Mixed types + opaque occluder and fluid height metadata.
for x,id in enumerate([1,2,3,4,5],5):scenes[0][idx(x,8,9)]=id
metas[0][idx(7,8,9)]=3
# Checkerboard isolated flora has exactly 32768 quads (overflow).
scenes[1]=[2 if (x+y+z)%2 else 0 for y in range(32) for z in range(32) for x in range(32)]
# A pure opaque job skipped by misc runs, a single plant, and far LOD skip.
scenes[2][idx(9,9,9)]=5;scenes[3][idx(9,9,9)]=2;scenes[4][idx(9,9,9)]=2
jobslots=[3,1,2,0,4];J=len(jobslots)
def table(ranges):
    return b''.join(struct.pack('4I20i',s*16384,s*8192,base,n,s*32,0,0,8 if s==4 else 0,*([-1]*16)) for s,(base,n) in enumerate(ranges))
def params(first,base=0,cap=0):buffer(0,words([first,J,base,cap]),0x8A11)
def run(p,base=0,cap=0):
    use(p)
    # slot 2 is pure opaque: skip job index 2, just as MeshDispatchRuns does.
    for first,n in [(0,2),(3,2)]:params(first,base,cap);dispatch(512,n,1)
    barrier(0x2000|0x0200);assert err()==0
bs=[buffer(0,struct.pack(f'{len(scenes)*N}H',*(v for b in scenes for v in b))),buffer(1,b''.join(metas)),buffer(2,table([(0,0)]*len(scenes))),buffer(3,words(materials)),buffer(4,words(shape)),buffer(5,words(box)),buffer(6,bytes(J*4)),buffer(7,bytes(32)),buffer(8,words(jobslots))]
run(count);counts=read(bs[6],J)
assert counts[0]==2 and counts[1]==32768 and counts[2]==0 and counts[3]>0 and counts[4]==0,counts
ranges=[(0,0)]*len(scenes);cursor=1
for j,s in enumerate(jobslots):ranges[s]=(cursor,counts[j]);cursor+=counts[j]+1
bs[2]=buffer(2,table(ranges));bs[6]=buffer(6,bytes(J*4));bs[7]=buffer(7,words([guard]*(cursor*8)))
run(emit);assert read(bs[6],J)==counts
legacy=read(bs[7],cursor*8)
def records(w,offset,n):return sorted(tuple(w[i:i+8]) for i in range(offset*8,(offset+n)*8,8))
ref=[records(legacy,ranges[s][0],counts[j]) for j,s in enumerate(jobslots)]
for cap in (4096,2,1):
    first=7;end=first+cap*J;guarded=[guard]*((end+3)*8)
    # Poison slot ranges: fast writes must use batch-relative slab, not these.
    bs[2]=buffer(2,table([(0,0)]*len(scenes)));bs[6]=buffer(6,bytes(J*4));bs[7]=buffer(7,words(guarded))
    run(emit,first,cap);assert read(bs[6],J)==counts
    actual=read(bs[7],len(guarded))
    for j,n in enumerate(counts):
        offset=first+j*cap;written=min(n,cap)
        got=records(actual,offset,written)
        if n<=cap:assert got==ref[j],(cap,j,n)
        else:
            allowed=set(ref[j]);assert all(q in allowed for q in got),(cap,j,n)
        guarded[offset*8:(offset+written)*8]=actual[offset*8:(offset+written)*8]
    assert actual==guarded,(cap,'guard')
    print(f'Stage 19 misc direct emit PASS: cap={cap}, counts={counts}, exact fit/overflow/guards/split jobs')
print('Stage 19 adapted GLSL direct misc emit: 3 scenarios PASS (not Vulkan)')
