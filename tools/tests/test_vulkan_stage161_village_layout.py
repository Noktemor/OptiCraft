#!/usr/bin/env python3
"""Stage161 compute layout vs production Village_Layout.cpp (Mesa/EGL, UBSan).
The supplied height field is synthetic; this is not a live Vulkan dispatch test.
"""
import ctypes as C
import random
import struct
import subprocess
import tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
SLOTS=477
FIRST_HOUSE=437
CPP=r'''
#include "world/generation/Gpu_Village_Layout.h"
#include "world/generation/Structure_Placement.h"
#include "world/generation/Village_Layout.h"
#include <cassert>
#include <iostream>
#include <vector>
using namespace Gpu_Village_Layout;
int main(){
 static_assert(building(uint32_t(Structure_Template_Id::Well),0)==14);
 uint32_t n;std::cin>>n;std::vector<Site> sites(n);std::vector<int> modes(n);
 for(uint32_t i=0;i<n;++i)std::cin>>sites[i].x>>sites[i].z>>sites[i].radius>>sites[i].seed>>modes[i];
 Push p{};assert(prepare(sites,query_phase,p)&&p.count==n&&p.phase==0);
 assert(prepare(sites,resolve_phase,p)&&p.phase==1);assert(!prepare(sites,2,p));
 assert(!prepare({},0,p));Site bad{INT32_MAX,0,60,0};assert(!prepare(std::span(&bad,1),0,p));
 bad={0,0,121,0};assert(!prepare(std::span(&bad,1),0,p));
 std::vector<Site> too_many(max_sites+1,Site{0,0,60,0});assert(!prepare(too_many,0,p));
 for(uint32_t i=0;i<n;++i){auto s=sites[i];int mode=modes[i];
  auto h=[&](int x,int z){int dx=x-s.x+132,dz=z-s.z+132;switch(mode){
   case 0:return 80;case 1:return 62;case 2:return 72+(dx/12+dz/15)%9;
   case 3:return 60+(dx*17+dz*23)%33;case 4:return 75+(dx/25)%4;
   default:return 120+(dx/16+dz/17)%12;}};
  auto plan=make_village_plan(s.seed,Village_Site{s.x,s.z,s.radius},h);
  std::cout<<plan.roads.size()<<' '<<plan.buildings.size()<<'\n';
  for(auto a:plan.roads)std::cout<<a.x<<' '<<a.y<<' '<<a.z<<' '<<road<<'\n';
  for(auto a:plan.buildings)std::cout<<a.entrance_world_x<<' '<<a.base_world_y<<' '<<a.entrance_world_z<<' '<<building(uint32_t(a.template_id),a.rotation)<<'\n';
 }
}
'''
def height(s,x,z):
    dx,dz=x-s[0]+132,z-s[1]+132
    assert 0<=dx<=264 and 0<=dz<=264,(s,x,z)
    m=s[4]
    return [80,62,72+(dx//12+dz//15)%9,60+(dx*17+dz*23)%33,75+(dx//25)%4,120+(dx//16+dz//17)%12][m]
def pack_int(a):return struct.pack('<%di'%len(a),*a)
def read(b,n):
    a=(C.c_int32*n)();gl.bind(0x90D2,b);gl.getsub(0x90D2,0,C.sizeof(a),a);return list(a)
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u]);delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
prog=gl.program('worldgen_village_layout.comp',b'uniform uint count,phase;')
rng=random.Random(161)
sites=[]
for k in range(384):
    x,z=rng.randrange(-2000000,2000001),rng.randrange(-2000000,2000001)
    if k<12:x,z=[-2147483648+132,2147483647-132,0,-1][k%4],[2147483647-132,-2147483648+132,-1,0][k%4]
    sites.append((x,z,60+k%61,rng.getrandbits(32),k%6))
with tempfile.TemporaryDirectory() as td:
    p=Path(td);(p/'ref.cpp').write_text(CPP)
    # Layout does not use GLM; only the block metadata header declares vec4.
    (p/'glm').mkdir();(p/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 {float x,y,z,w;constexpr vec4(float a=0):x(a),y(a),z(a),w(a){} };}\n')
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(p),'-I',str(ROOT/'src'),str(p/'ref.cpp'),str(ROOT/'src/world/generation/Village_Layout.cpp'),'-o',str(p/'ref')],check=True)
    raw=str(len(sites))+'\n'+'\n'.join(' '.join(map(str,s)) for s in sites)+'\n'
    ref=iter(subprocess.check_output([str(p/'ref')],input=raw.encode()).decode().splitlines())
    roads=houses=0;codes=set();sentinel=0x12345678;guard=pack_int([sentinel]*16)
    for start in range(0,len(sites),32):
        batch=sites[start:start+32];n=len(batch);size=n*SLOTS
        a=gl.buffer(0,b''.join(struct.pack('<iiiI',*s[:4]) for s in batch));q=gl.buffer(1,bytes(size*48)+guard)
        h=gl.buffer(2,bytes(size*20));o=gl.buffer(3,bytes(size*16)+guard)
        gl.use(prog);u1ui(gl.loc(prog,b'count'),n);u1ui(gl.loc(prog,b'phase'),0)
        gl.dispatch(8,n,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
        queries=read(q,size*12+16);assert queries[-16:]==[sentinel]*16
        hs=[]
        for idx in range(size):
            s=batch[idx//SLOTS];x,z,code,res,*corners=queries[idx*12:idx*12+12]
            assert res==0
            if not code:assert not any((x,z,*corners));hs.extend([0]*5);continue
            hs.append(height(s,x,z))
            if idx%SLOTS>=FIRST_HOUSE:
                hs.extend(height(s,*corners[j:j+2]) for j in range(0,8,2))
            else:assert not any(corners);hs.extend([0]*4)
        rawh=C.create_string_buffer(pack_int(hs));gl.bind(0x90D2,h);gl.bdata(0x90D2,len(hs)*4,rawh,0x88E8)
        u1ui(gl.loc(prog,b'phase'),1);gl.dispatch(8,n,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
        results=read(o,size*4+16);assert results[-16:]==[sentinel]*16
        for j,s in enumerate(batch):
            out=[tuple(results[k:k+4]) for k in range(j*SLOTS*4,(j+1)*SLOTS*4,4)]
            assert all(v[3] or v==(0,0,0,0) for v in out)
            r=[v for v in out[1:FIRST_HOUSE] if v[3]];b=[v for v in [out[0],*out[FIRST_HOUSE:]] if v[3]]
            nr,nb=map(int,next(ref).split());expected=[tuple(map(int,next(ref).split())) for _ in range(nr+nb)]
            assert len(r)==nr and len(b)==nb and r+b==expected,(s,len(r),nr,len(b),nb)
            roads+=nr;houses+=nb;codes.update(v[3] for v in b)
        for buf in [a,q,h,o]:delete(1,C.byref(buf))
    assert next(ref,None) is None
    assert codes==set(range(2,15)),codes
    print(f'Stage161: {len(sites)} sites, {len(sites)*SLOTS} candidate slots, {roads} road tiles, {houses} buildings; exact CPU order/coordinates/template/rotation; EGL + UBSan PASS')
