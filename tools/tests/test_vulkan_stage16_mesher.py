#!/usr/bin/env python3
"""Execute adapted Count/Emit GLSL against the previous exact greedy algorithm.
Uses Mesa EGL, not Vulkan; tests packed records, all directions, neighbors and LOD.
"""
import ctypes as C
from pathlib import Path
import random
import runpy
import struct

ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
shader,buffer,use,attach,link,newprog,getpr,bind,getsub,dispatch,barrier,err,u,i=(ns[k] for k in ('shader','buffer','use','attach','link','newprog','getpr','bind','getsub','dispatch','barrier','err','u','i'))
shaders=ns['SHADERS']

def program(name):
    p=newprog();attach(p,shader(shaders/name));link(p)
    ok=i();getpr(p,0x8B82,C.byref(ok));assert ok.value,name
    return p

count=program('voxel_count.comp');emit=program('voxel_emit.comp')
N=32;V=N**3
D=((-1,0,0),(1,0,0),(0,-1,0),(0,1,0),(0,0,-1),(0,0,1))
FLAGS={1:3,40000:3,2:1}
rng=random.Random(16)
def pos(f,s,y,x):
    return (s,y,x) if f<2 else (x,s,y) if f<4 else (x,y,s)
def idx(p):
    x,y,z=p;return y*1024+z*32+x

def exact(blocks,meta,light,neighbor,neighbor_light,links,lod,fast):
    out=[]
    for f,d in enumerate(D):
        for s in ([(31 if f&1 else 0)] if fast else range(32)):
            keys=[]
            for y in range(32):
                for x in range(32):
                    p=pos(f,s,y,x);c=idx(p);mat=blocks[c]
                    if not FLAGS.get(mat,0)&1:
                        keys.append(None);continue
                    q=tuple(p[k]+d[k] for k in range(3))
                    if all(0<=v<32 for v in q):
                        j=idx(q);near=blocks[j];lit=light[j]
                    elif links[f]>=0:
                        j=idx(tuple(v%32 for v in q));near=neighbor[j];lit=neighbor_light[j]
                    else:
                        near=0;lit=light[c]
                    keys.append(None if FLAGS.get(near,0)&2 else (1 if lod else (mat,meta[c],lit)))
            for y in range(32):
                x=0
                while x<32:
                    key=keys[y*32+x]
                    if key is None:x+=1;continue
                    w=1
                    while x+w<32 and keys[y*32+x+w]==key:w+=1
                    h=1
                    while y+h<32 and all(keys[(y+h)*32+x+j]==key for j in range(w)):h+=1
                    for j in range(h):
                        for k in range(w):keys[(y+j)*32+x+k]=None
                    p=pos(f,s,y,x);mat=blocks[idx(p)]
                    out.append((p[0]|p[1]<<5|p[2]<<10|f<<15|(mat&16383)<<18,
                                (mat>>14)|(w-1)<<18|(h-1)<<23|int(lod)<<28))
                    x+=w
    return sorted(out)

def run(name,blocks,meta,light,neighbor,neighbor_light,links,flags):
    lod=bool(flags&16);fast=bool(flags&4)
    expected=exact(blocks,meta,light,neighbor,neighbor_light,links,lod,fast)
    material=[0]*65536
    for key,value in FLAGS.items():material[key]=value
    def slot(cap):
        return struct.pack('4I12i',0,0,cap,1,0,0,0,flags,*links,-1,-1)+struct.pack('4I12i',16384,0,0,1,32,0,0,9,*([-1]*8))
    # two source chunks in the buffers, only slot 0 is dispatched
    buffer(0,struct.pack('4I',0,1,0,0),0x8A11)
    bs=[buffer(0,struct.pack(f'{2*V}H',*(blocks+neighbor))),buffer(1,slot(0)),buffer(2,bytes(4)),
        buffer(3,bytes(max(8,len(expected)*8))),buffer(4,struct.pack('65536I',*material)),
        buffer(5,bytes(32)),buffer(6,bytes(4)),buffer(7,bytes(16)),
        buffer(8,bytes(meta)+bytes(V)),buffer(9,bytes(light)+bytes(neighbor_light)),buffer(10,bytes(16))]
    def read_counter():
        val=u();bind(0x90D2,bs[2]);getsub(0x90D2,0,4,C.byref(val));return val.value
    groups=6 if fast else 192
    use(count);dispatch(groups,1,1);barrier(0x2000|0x0200);assert err()==0
    assert read_counter()==len(expected),(name,read_counter(),len(expected))
    bs[1]=buffer(1,slot(len(expected)));bs[2]=buffer(2,bytes(4))
    use(emit);dispatch(groups,1,1);barrier(0x2000|0x0200);assert err()==0
    assert read_counter()==len(expected),(name,'emit')
    if expected:
        actual=(u*(len(expected)*2))();bind(0x90D2,bs[3]);getsub(0x90D2,0,C.sizeof(actual),actual)
        assert sorted(zip(actual[::2],actual[1::2]))==expected,name
    print(f'Adapted Count/Emit exact greedy PASS: {name}, {len(expected)} rectangles')

zero=[0]*V;light=[240]*V;missing=[-1]*6
run('empty',zero,zero,light,zero,light,missing,9)
run('solid six-plane fast path',[1]*V,zero,light,zero,light,missing,13)
checker=[1 if (x+y+z)%2 else 0 for y in range(32) for z in range(32) for x in range(32)]
run('checkerboard',checker,zero,light,zero,light,missing,9)
blocks=[rng.choice([0,0,1,2,40000]) for _ in range(V)]
meta=[rng.randrange(3) for _ in range(V)];lights=[rng.choice([0,15,240,255]) for _ in range(V)]
neighbor=[rng.choice([0,1,40000]) for _ in range(V)]
neighbor_light=[rng.randrange(256) for _ in range(V)]
run('mixed material/meta/light + six resident boundaries',blocks,meta,lights,neighbor,neighbor_light,[16384]*6,9)
run('LOD with mixed material and neighbor',blocks,meta,lights,neighbor,neighbor_light,[16384,-1,16384,-1,16384,-1],25)
# Structured surfaces force vertical merging through holes and key boundaries.
stripes=[1 if (x%7!=0 and z%5!=0 and y<17) else 40000 if (x+z)%9==0 else 0 for y in range(32) for z in range(32) for x in range(32)]
run('long runs and holes',stripes,zero,light,zero,light,missing,9)
print('Stage 16: 6 actual adapted Count/Emit execution cases PASS (not Vulkan)')
