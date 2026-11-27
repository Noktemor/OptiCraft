#!/usr/bin/env python3
"""Stage163: Stage162->stable GPU compaction->Stage161 indirect, real Mesa EGL.
Synthetic height/river providers run on the GPU. The complete chain has ZERO
GPU->CPU intermediate readbacks; final results compared with production C++.
This is a shader-contract test, NOT proof of live Vulkan runtime integration.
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
SENTINEL=0x5a78321a

REF=r'''
#include "world/generation/Gpu_Village_Compact.h"
#include "world/generation/Structure_Placement.h"
#include "world/generation/River_Network.h"
#include "world/generation/Village_Layout.h"
#include <cassert>
#include <iostream>
#include <utility>
#include <vector>
using namespace Gpu_Village_Compact;
static uint32_t river_seed;
static int height(int x,int z){uint32_t n=uint32_t(x)*17u+uint32_t(z)*23u;return 72+int((n/7u)%3u);}
River_Network::River_Network(uint32_t seed,Height_Fn hf,int sea):m_seed(seed),m_sea_level(sea),m_height(std::move(hf)){}
River_Network::~River_Network()=default;
River_Network::Column River_Network::column_at(int x,int z) const {
  uint32_t n=uint32_t(x)*31u+uint32_t(z)*19u+river_seed*71u;
  Column c{};c.river=n%37u==0u;return c;
}
int main(){
  using namespace Gpu_Village_Sites;
  static_assert(sizeof(DispatchPair)==2*sizeof(Dispatch));
  static_assert(sizeof(Statistics)==16);
  int n;std::cin>>n;std::vector<Cell> cells(n);
  for(int i=0;i<n;++i)std::cin>>cells[i].cell_x>>cells[i].cell_z>>cells[i].seed>>cells[i].sea_level;
  Gpu_Village_Compact::Push p{};assert(Gpu_Village_Compact::prepare(cells,p)&&p.count==unsigned(n));
  for(auto c:cells){
    river_seed=c.seed;auto h=[](int x,int z){return height(x,z);};
    River_Network river(c.seed,h,c.sea_level);
    Structure_Placement placement(c.seed,h,&river,c.sea_level);
    auto s=placement.village_in_cell(c.cell_x,c.cell_z);
    if(!s){std::cout<<"NONE\n";continue;}
    auto plan=make_village_plan(c.seed,Village_Site{s->x,s->z,s->radius},h);
    std::cout<<"SITE "<<s->x<<' '<<s->z<<' '<<s->radius<<' '<<c.seed<<' '<<plan.roads.size()<<' '<<plan.buildings.size()<<'\n';
    for(auto r:plan.roads)std::cout<<r.x<<' '<<r.y<<' '<<r.z<<" 1\n";
    for(auto b:plan.buildings)std::cout<<b.entrance_world_x<<' '<<b.base_world_y<<' '<<b.entrance_world_z<<' '<<Gpu_Village_Layout::building(uint32_t(b.template_id),b.rotation)<<'\n';
  }
}
'''
SITE_SAMPLER='''#version 450
layout(local_size_x=64) in;
struct Cell {int x,z;uint seed;int sea;};
layout(std430,binding=0) readonly buffer Queries {ivec4 points[];};
layout(std430,binding=1) readonly buffer Cells {Cell cells[];};
layout(std430,binding=2) writeonly buffer Responses {ivec2 samples[];};
uniform uint count;
int heightAt(int x,int z){uint n=uint(x)*17u+uint(z)*23u;return 72+int((n/7u)%3u);}
void main(){uint t=gl_GlobalInvocationID.x;if(t>=count*9u)return;uint i=t/9u;ivec2 p=points[t].xy;uint n=uint(p.x)*31u+uint(p.y)*19u+cells[i].seed*71u;samples[t]=ivec2(heightAt(p.x,p.y),int(n%37u==0u));}
'''
LAYOUT_SAMPLER='''#version 450
layout(local_size_x=64) in;
struct Query {ivec4 base,front,back;};
layout(std430,binding=0) readonly buffer Queries {Query queries[];};
layout(std430,binding=1) writeonly buffer Heights {int heights[];};
int h(ivec2 p){uint n=uint(p.x)*17u+uint(p.y)*23u;return 72+int((n/7u)%3u);}
void main(){uint site=gl_GlobalInvocationID.y,slot=gl_GlobalInvocationID.x;if(slot>=477u)return;uint i=site*477u+slot;Query q=queries[i];heights[i*5u]=h(q.base.xy);heights[i*5u+1u]=h(q.front.xy);heights[i*5u+2u]=h(q.front.zw);heights[i*5u+3u]=h(q.back.xy);heights[i*5u+4u]=h(q.back.zw);}
'''

def generated_program(source):
    create=gl.create;sourcegl=gl.source;compile_=gl.compile_;getsh=gl.getsh
    shader=create(0x91B9);src=C.c_char_p(source.encode());sourcegl(shader,1,C.byref(src),None);compile_(shader)
    ok=gl.i();getsh(shader,0x8B81,C.byref(ok))
    if not ok.value:
        log=C.create_string_buffer(8192);gl.getlog(shader,len(log),None,log);raise RuntimeError(log.value.decode())
    p=gl.newprog();gl.attach(p,shader);gl.link(p);gl.getpr(p,0x8B82,C.byref(ok));assert ok.value
    return p

def readints(b,n):
    values=(C.c_int32*n)();gl.bind(0x90D2,b);gl.getsub(0x90D2,0,C.sizeof(values),values)
    return list(values)

def binding(slot,b):gl.bbase(0x90D2,slot,b)
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u])
delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
indirect=gl.gl('glDispatchComputeIndirect',None,[gl.ssize])

def run():
    with tempfile.TemporaryDirectory() as d:
        d=Path(d);(d/'ref.cpp').write_text(REF);(d/'glm').mkdir()
        (d/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 {float x,y,z,w;constexpr vec4(float a=0):x(a),y(a),z(a),w(a){} };}\n')
        subprocess.run(['g++','-std=c++20','-O2','-UNDEBUG','-fsanitize=undefined','-fno-sanitize-recover=all',
            '-I',str(d),'-I',str(ROOT/'src'),str(d/'ref.cpp'),
            str(ROOT/'src/world/generation/Structure_Placement.cpp'),
            str(ROOT/'src/world/generation/Village_Layout.cpp'),'-pthread','-o',str(d/'ref')],check=True)
        rng=random.Random(163)
        all_batches=[]
        for n in [1,64,65,256,1024,1024]:
            batch=[]
            for k in range(n):
                x=rng.randrange(-1500000,1500000);z=rng.randrange(-1500000,1500000)
                if k<4: x,z=[(0,0),(-1,0),(6710885,-6710886),(-6710886,6710885)][k]
                seed=rng.getrandbits(32)
                sea=105 if len(all_batches)==5 else (63 if k%13 else 71)
                batch.append((x,z,seed,sea))
            all_batches.append(batch)
        site_prog=gl.program('worldgen_village_sites.comp',b'uniform uint count,phase;')
        compact_prog=gl.program('worldgen_village_compact.comp',b'uniform uint count;')
        layout_prog=gl.program('worldgen_village_layout.comp',b'uniform uint count,phase;')
        site_sample=generated_program(SITE_SAMPLER);layout_sample=generated_program(LAYOUT_SAMPLER)
        total_sites=total_roads=total_buildings=0
        for batch in all_batches:
            n=len(batch)
            input_text=str(n)+'\n'+'\n'.join(' '.join(map(str,c)) for c in batch)+'\n'
            lines=iter(subprocess.check_output([str(d/'ref')],input=input_text.encode()).decode().splitlines())
            expected_sites=[];expected_plans=[]
            for c in batch:
                line=next(lines).split()
                if line[0]=='NONE':continue
                assert line[0]=='SITE'
                x,z,r,seed,nroads,nbuildings=map(int,line[1:])
                expected_sites.append((x,z,r,seed));expected_plans.append((
                    [tuple(map(int,next(lines).split())) for _ in range(nroads)],
                    [tuple(map(int,next(lines).split())) for _ in range(nbuildings)]))
            assert next(lines,None) is None
            guard=struct.pack('<16I',*[SENTINEL]*16)
            ins=gl.buffer(0,b''.join(struct.pack('<iiIi',*c) for c in batch))
            cand=gl.buffer(1,bytes(n*16)+guard)
            sq=gl.buffer(2,bytes(n*9*16)+guard)
            sr=gl.buffer(3,bytes(n*9*8)+guard)
            accepted=gl.buffer(4,bytes(n*16)+guard)
            compact=gl.buffer(1,bytes(n*16)+guard)
            commands=gl.buffer(2,bytes(24)+guard)
            stats=gl.buffer(3,bytes(16)+guard)
            allocated=[ins,cand,sq,sr,accepted,compact,commands,stats]
            # Stage162: candidate coordinates, GPU height/river samples, accept/reject.
            for slot,b in enumerate([ins,cand,sq,sr,accepted]):binding(slot,b)
            gl.use(site_prog);u1ui(gl.loc(site_prog,b'count'),n);u1ui(gl.loc(site_prog,b'phase'),0)
            gl.dispatch((n+63)//64,1,1);gl.barrier(0x2000)
            for slot,b in enumerate([sq,ins,sr]):binding(slot,b)
            gl.use(site_sample);u1ui(gl.loc(site_sample,b'count'),n)
            gl.dispatch((n*9+63)//64,1,1);gl.barrier(0x2000)
            for slot,b in enumerate([ins,cand,sq,sr,accepted]):binding(slot,b)
            gl.use(site_prog);u1ui(gl.loc(site_prog,b'phase'),1)
            gl.dispatch((n+63)//64,1,1);gl.barrier(0x2000)
            # Stage163: stable compact + both Vulkan-style indirect commands.
            for slot,b in enumerate([accepted,compact,commands,stats]):binding(slot,b)
            gl.use(compact_prog);u1ui(gl.loc(compact_prog,b'count'),n)
            gl.dispatch(1,1,1);gl.barrier(0x2000|0x0040)
            # No intermediate glGetBufferSubData or CPU count used to choose layout dispatch.
            q=gl.buffer(1,bytes(n*SLOTS*48)+guard)
            h=gl.buffer(2,bytes(n*SLOTS*5*4)+guard)
            out=gl.buffer(3,bytes(n*SLOTS*16)+guard)
            allocated.extend([q,h,out])
            for slot,b in enumerate([compact,q,h,out]):binding(slot,b)
            gl.use(layout_prog);u1ui(gl.loc(layout_prog,b'count'),1024);u1ui(gl.loc(layout_prog,b'phase'),0)
            gl.bind(0x90EE,commands);indirect(0);gl.barrier(0x2000)
            binding(0,q);binding(1,h)
            gl.use(layout_sample)
            gl.bind(0x90EE,commands);indirect(0);gl.barrier(0x2000)
            for slot,b in enumerate([compact,q,h,out]):binding(slot,b)
            gl.use(layout_prog);u1ui(gl.loc(layout_prog,b'phase'),1)
            gl.bind(0x90EE,commands);indirect(12);gl.barrier(0x2000|0x0200)
            assert gl.err()==0,'GL error in full indirect chain'
            # Only now read results, as final validation (never for orchestration).
            st=readints(stats,20);cmd=readints(commands,22)
            assert st[:4]==[len(expected_sites),n,0,0],(n,st[:4],len(expected_sites))
            assert cmd[:6]==[8,len(expected_sites),1,8,len(expected_sites),1],(n,cmd[:6])
            assert st[4:]==[SENTINEL]*16 and cmd[6:]==[SENTINEL]*16
            accepted_read=readints(accepted,n*4+16)
            assert accepted_read[-16:]==[SENTINEL]*16
            comp=readints(compact,n*4+16)
            assert comp[-16:]==[SENTINEL]*16
            got_sites=[tuple(comp[i*4:i*4+3])+(comp[i*4+3]&0xffffffff,) for i in range(len(expected_sites))]
            assert got_sites==expected_sites,(n,got_sites[:3],expected_sites[:3])
            result=readints(out,n*SLOTS*4+16)
            assert result[-16:]==[SENTINEL]*16
            for i,(roads,buildings) in enumerate(expected_plans):
                base=i*SLOTS*4
                slots=[tuple(result[base+k*4:base+k*4+4]) for k in range(SLOTS)]
                got_roads=[v for v in slots[1:FIRST_HOUSE] if v[3]]
                got_buildings=[v for v in [slots[0],*slots[FIRST_HOUSE:]] if v[3]]
                assert got_roads==roads,(n,i,'roads',len(got_roads),len(roads),got_roads[:3],roads[:3])
                assert got_buildings==buildings,(n,i,'buildings',len(got_buildings),len(buildings))
                total_roads+=len(roads);total_buildings+=len(buildings)
            total_sites+=len(expected_sites)
            for b in allocated:delete(1,C.byref(b))
            print(f'Stage163 batch {n}: compact={len(expected_sites)}, roads={sum(len(x[0]) for x in expected_plans)}, buildings={sum(len(x[1]) for x in expected_plans)}, GPU indirect/guards/CPU reference PASS',flush=True)
        print(f'Stage163 FULL CHAIN: {sum(map(len,all_batches))} cells, {total_sites} accepted sites, {total_roads} roads, {total_buildings} buildings; CPU parity, zero intermediate readback, Mesa/EGL+UBSan PASS')

if __name__=='__main__':run()
