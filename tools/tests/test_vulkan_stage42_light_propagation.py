#!/usr/bin/env python3
"""Isolated local propagation: adapted production GLSL vs independent BFS,
plus exact production fixed-point certificate under UBSan. Not Vulkan timing."""
import ctypes as C
from collections import deque
from pathlib import Path
import random
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
helper=Path(__file__).with_name('test_vulkan_stage38_overlay_packet.py').read_text()
exec(helper[helper.index('helper = '):helper.index('# Actual production C++ compiler')],globals())
# Compile the dedicated propagation shader rather than the overlay shader used
# by the shared EGL helper. Only push-constant syntax is adapted for OpenGL.
text=(root/'assets/vulkan_shaders/worldgen_light_propagate.comp').read_text()
text=re.sub(r'layout\(push_constant,std430\) uniform Params \{.*?\};',
            'uniform uint blockBase, transparencyBase, readBase, writeBase, tileOrigin;',text,flags=re.S)
sh=create(0x91B9); raw=C.c_char_p(text.encode());source(sh,1,C.byref(raw),None);compile_(sh)
ok=i();getsh(sh,0x8B81,C.byref(ok))
if not ok.value:
    log=C.create_string_buffer(8192);getlog(sh,len(log),None,log);raise RuntimeError(log.value.decode())
prog=newprog();attach(prog,sh);link(prog);getpr(prog,0x8B82,C.byref(ok));assert ok.value
use(prog)
N=32768; W=N//4; B=N//2; T=2048; guard=0xdeadbeef
rng=random.Random(42)

def adj(i):
    if i&31:yield i-1
    if i&31!=31:yield i+1
    if (i>>5)&31:yield i-32
    if (i>>5)&31!=31:yield i+32
    if i>>10:yield i-1024
    if i>>10!=31:yield i+1024

def bfs(ids,transparent,seeds):
    result=[0]*N
    for shift in (0,4):
        v=[(b>>shift)&15 for b in seeds]
        queue=deque(i for i,b in enumerate(v) if b>1)
        while queue:
            p=queue.popleft();level=v[p]-1
            if level<=0:continue
            for j in adj(p):
                if transparent[ids[j]] and v[j]<level:
                    v[j]=level
                    if level>1:queue.append(j)
        for i,b in enumerate(v):result[i]|=b<<shift
    return result

def packed(a):return [sum(a[i+j]<<(j*8) for j in range(4)) for i in range(0,N,4)]

def scene(n):
    ids=[0]*N; seeds=[0]*N
    if n==1:seeds[0]=0xfe  # exactly 14 steps sky; no wrap at any edge
    if n==2:
        ids[-1]=65535; seeds[-1]=0x0e  # opaque source
    if n==3:
        ids=[65535]*N; seeds[N//2]=0xfe  # opaque receivers do not accept light
    if n==4:
        for z in range(32):
            for x in range(32):
                if (z,x)!=(15,15):ids[16*1024+z*32+x]=65535
                seeds[31*1024+z*32+x]=0xf0
        seeds[15*1024+15*32+15]=14
    if n==5:
        seeds[16*1024+16*32+16]=0xf1
        seeds[16*1024+16*32+17]=0x1e  # channels must not compete
    if n==6:
        for j in range(N):
            if j&31==15:ids[j]=65535
        seeds[16*1024+16*32+14]=0xfe
    if n==7:
        # Opaque emitters along all six borders; corner edges cannot wrap.
        for j in (0,31,992,1023,31744,31775,32736,32767):
            ids[j]=65535;seeds[j]=0xfe
    if n==8:
        ids=[rng.randrange(65536) for _ in range(N)]
        for _ in range(1100):seeds[rng.randrange(N)]=rng.randrange(256)
    if n==9:
        ids=[rng.choice([0,0,0,65535,65534]) for _ in range(N)]
        for _ in range(90):seeds[rng.randrange(N)]=rng.randrange(256)
    if n==10:seeds=[255]*N
    if n==11:
        # Four-byte ownership stress, sources spanning every packed lane.
        for j in range(0,N,31):seeds[j]=rng.randrange(256)
    return ids,seeds

cpp=r'''
#include "world/generation/Generation_Light_Propagation.h"
#include <array>
#include <cassert>
#include <iostream>
using namespace Generation_Light_Propagation;
int main(){
 std::array<uint32_t,block_words> blocks{};
 std::array<uint32_t,light_words> seeds{},result{};
 std::array<uint32_t,transparency_words> bits{};
 std::array<bool,65536> transparent{};
 auto read=[](auto& a){std::cin.read(reinterpret_cast<char*>(a.data()),a.size()*sizeof(a[0]));};
 read(blocks);read(bits);read(seeds);read(result);assert(std::cin);
 for(size_t i=0;i<transparent.size();++i)transparent[i]=(bits[i/32]>>(i%32))&1u;
 static_assert(passes==14&&workgroups==128&&iteration(3,9,15,20000,0).readBase==15&&
               iteration(3,9,15,20000,13).writeBase==15 &&
               preserved_iteration(3,9,15,20000,30000,0).readBase==15 &&
               preserved_iteration(3,9,15,20000,30000,13).writeBase==30000);
 for(unsigned face=0;face<6;++face) {
   std::array<bool,voxels> seen{},other{};size_t count=0;
   for_each_face_pair(face,[&](size_t a,size_t b){
       assert(a<voxels&&b<voxels&&!seen[a]&&!other[b]);seen[a]=other[b]=true;++count;
       auto coord=[](size_t i,unsigned axis){return axis==0?i&31u:axis==1?i>>10u:(i>>5u)&31u;};
       for(unsigned axis=0;axis<3;++axis){
           if(axis==face/2) assert(coord(a,axis)==((face&1)?31u:0u)&&coord(b,axis)==((face&1)?0u:31u));
           else assert(coord(a,axis)==coord(b,axis));
       }
   });assert(count==1024);
 }
 assert(matches(seeds,result,blocks,transparent.data()));
 for(size_t i: {size_t(0),size_t(31),size_t(1024),voxels-1}) {
   for(unsigned shift: {0u,4u}) {
     result[i/4]^=1u<<((i&3u)*8u+shift);
     assert(!matches(seeds,result,blocks,transparent.data()));
     result[i/4]^=1u<<((i&3u)*8u+shift);
   }
 }
 assert(!matches(seeds,std::span(result).first(light_words-1),blocks,transparent.data()));
 assert(!matches(seeds,result,blocks,nullptr));
}
'''
with tempfile.TemporaryDirectory() as td:
    p=Path(td);f=p/'verify.cpp';f.write_text(cpp)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all',
                    '-I',str(root/'src'),str(f),'-o',str(p/'verify')],check=True)
    for n in range(12):
        ids,seeds=scene(n)
        transparent=[i%5!=1 for i in range(65536)];transparent[0]=True;transparent[65535]=False;transparent[65534]=False
        bits=[sum(int(transparent[i+j])<<j for j in range(32)) for i in range(0,65536,32)]
        blocks=[ids[i]|(ids[i+1]<<16) for i in range(0,N,2)]
        seed_words=packed(seeds);expected=packed(bfs(ids,transparent,seeds))
        bo=n+3;to=n+5;ro=n+7;wo=ro+W+13;wb=wo+W+11
        b=buffer(0,[guard]*bo+blocks+[guard]*9)
        t=buffer(3,[guard]*to+bits+[guard]*9)
        l=buffer(4,[guard]*ro+seed_words+[guard]*13+[guard]*W+[guard]*11+[guard]*W+[guard]*9)
        for name,value in [('blockBase',bo),('transparencyBase',to)]:u1ui(loc(prog,name.encode()),value)
        for step in range(14):
            r,w=(ro,wo) if step==0 else (wo,wb) if step%2 else (wb,wo)
            u1ui(loc(prog,b'readBase'),r);u1ui(loc(prog,b'writeBase'),w)
            dispatch(129,1,1);barrier(0x2000)
        barrier(0x2000|0x0200);assert err()==0
        out=read(l,wb+W+9)
        assert out[wb:wb+W]==expected, f'BFS mismatch scene {n}'
        assert out[:ro]==[guard]*ro and out[ro:ro+W]==seed_words and out[ro+W:wo]==[guard]*13 and out[wo+W:wb]==[guard]*11 and out[-9:]==[guard]*9
        assert read(b,bo+B+9)==[guard]*bo+blocks+[guard]*9
        assert read(t,to+T+9)==[guard]*to+bits+[guard]*9
        subprocess.run([str(p/'verify')],input=pack(blocks+bits+seed_words+expected),check=True)
        for h in (b,t,l):delete(1,C.byref(h))
        print(f'Stage42 scene {n}: 32768 bytes and fixed-point certificate PASS',flush=True)
print('Stage42: 393216 packed light bytes (786432 channel levels), 12 scenes, 96 corruption rejections, UBSan and guards PASS')

# Boundary replay proof of concept: isolated fields are lower bounds of the
# combined solution. Seed the two touching faces, then run monotonic BFS across the combined
# volume (the BFS filters edges that cannot increase the receiver). This is not game wiring.
for axis in range(3):
    stride=(1,1024,32)[axis]
    def coordinate(i):return (i&31) if axis==0 else (i>>10) if axis==1 else ((i>>5)&31)
    def neighbors(p):
        chunk,i=divmod(p,N)
        for j in adj(i):yield chunk*N+j
        if chunk==0 and coordinate(i)==31:yield N+i-31*stride
        if chunk==1 and coordinate(i)==0:yield i+31*stride
    for wall in (False,True):
        ids=[[0]*N,[0]*N];seeds=[[0]*N,[0]*N]
        middle=16+16*32+16*1024
        a=middle+(30-coordinate(middle))*stride
        b=middle+(1-coordinate(middle))*stride
        seeds[0][a]=0xf1;seeds[1][b]=0x1e
        ids[0][a]=65535;ids[1][b]=65535
        if wall:
            for j in range(N):
                if coordinate(j)==0 and j%7!=0:ids[1][j]=65535
        local=[bfs(ids[k],transparent,seeds[k]) for k in range(2)]
        flat_ids=ids[0]+ids[1];flat_seeds=seeds[0]+seeds[1];flat_local=local[0]+local[1]
        def spread(initial,frontier):
            out=[0]*(2*N)
            for shift in (0,4):
                v=[(x>>shift)&15 for x in initial];q=deque(p for p in frontier if v[p]>1)
                while q:
                    p=q.popleft();level=v[p]-1
                    if level<=0:continue
                    for j in neighbors(p):
                        if transparent[flat_ids[j]] and v[j]<level:
                            v[j]=level
                            if level>1:q.append(j)
                for j,x in enumerate(v):out[j]|=x<<shift
            return out
        full=spread(flat_seeds,[p for p,x in enumerate(flat_seeds) if x])
        face=[p for p in range(2*N) if coordinate(p%N)==(31 if p<N else 0)]
        assert spread(flat_local,face)==full
print('Stage42 seam reference: 6 two-chunk cases, 393216 voxel comparisons, both channels and all axes PASS')
