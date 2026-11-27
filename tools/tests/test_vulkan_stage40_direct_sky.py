#!/usr/bin/env python3
"""Stage40: actual overlay+skylight GLSL in EGL; production CPU initialization under UBSan."""
import ctypes as C
from pathlib import Path
import random, re, struct, subprocess, tempfile
root=Path(__file__).resolve().parents[2]
# Share only EGL setup/SSBO helpers; do not run Stage38 scenarios here.
helper=Path(__file__).with_name('test_vulkan_stage38_overlay_packet.py').read_text()
exec(helper[helper.index('helper = '):helper.index('# Actual production C++ compiler')],globals())
rng=random.Random(40); guard=0xdeadbeef
for scene in range(9):
    transparent=[(j%7!=1) for j in range(65536)]
    transparent[0]=True;transparent[65535]=False
    terrain=[rng.randrange(33) for _ in range(1024)] if scene%3==2 else [0 if scene%3==0 else 32]*1024
    ids=[0]*32768
    if scene>=3:
        for c in range(1024):
            for y in range(rng.randrange(33)):
                ids[y*1024+c]=rng.randrange(65536)
    # Exercise final overlay writes (highest obstruction added and removed),
    # not just independent lighting over an unmodified base.
    ids[31*1024+1]=65535
    ops=[(31*1024<<16)|65535, ((31*1024+1)<<16)]
    group=(31*1024)//4
    expected=ids.copy();expected[31*1024]=65535;expected[31*1024+1]=0
    packed=[ids[i]|ids[i+1]<<16 for i in range(0,len(ids),2)]
    bits=[sum(int(transparent[i+j])<<j for j in range(32)) for i in range(0,65536,32)]
    off=7; buf=[buffer(0,[guard]*off+packed+[guard]*5),buffer(1,[0]*8192),buffer(2,[group,0,2]),
        buffer(3,ops+[guard]*(131072-len(ops))+terrain+bits),buffer(4,[guard]*(8192+1024+5))]
    for name,value in [('taskCount',1),('blockBase',off),('metaBase',0)]:u1ui(loc(prog,name.encode()),value)
    dispatch(1,1,1);barrier(0x2000)
    u1ui(loc(prog,b'taskCount'),0x80000000)
    dispatch(17,1,1);barrier(0x2000|0x0200);assert err()==0
    cut=[max(terrain[c],max((y+1 for y in range(32) if not transparent[expected[y*1024+c]]),default=0)) for c in range(1024)]
    out=read(buf[4],8192+1024+5)
    assert out[1:8192]==[guard]*8191 and out[8192:8192+1024]==cut and out[-5:]==[guard]*5
    assert read(buf[0],off+16384+5)==[guard]*off+[expected[i]|expected[i+1]<<16 for i in range(0,len(expected),2)]+[guard]*5
    for b in buf:delete(1,C.byref(b))
print('Stage40 EGL: 9216 direct-sky cutoffs after overlay, 294912 implied light voxels, guards PASS',flush=True)

h=(root/'src/world/chunks/Chunk.h').read_text();cpp=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
grid=h[h.index('class Chunk_Light_Grid {'):h.index('using Chunk_Neighbor_Lookup')]
init=cpp[cpp.index('    void init_chunk_sky_light('):cpp.index('    // Есть ли ненулевой свет')]
pre=r'''
#include "utils/configs/Config_World.h"
#include "world/generation/Generation_Sky.h"
#include "world/generation/Generation_Light_Propagation.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <limits>
#include <random>
#define OC_ZONE(x) ((void)0)
static int warnings=0;
#define LOG_WARN(x) (++warnings)
struct Chunk_Block_Grid {static constexpr size_t voxel_count=32768;};
'''
stub=r'''
struct Dimension_Info {bool has_sky_light=true,ground=true;};
struct World_Generator {Dimension_Info dim;std::array<int,1024> height{};const Dimension_Info& get_dimension()const{return dim;}
 int get_height(int x,int z)const{return height[size_t(z&31)*32+(x&31)];}};
struct Chunk {Chunk_Light_Grid light;std::array<int,1024> opaque{};int cy=0;
 int get_chunk_y()const{return cy;}int get_chunk_x()const{return -1;}int get_chunk_z()const{return -2;}
 int get_column_top_opaque(int x,int z)const{return opaque[z*32+x];}
 void set_all_sky_light(uint8_t n,std::array<bool,6>& faces){light.fill_sky(n,&faces);}
 void set_initial_direct_sky(std::span<const uint32_t> c,int b){light.set_initial_direct_sky(c,b);}
 void compact_light(){light.compact();}};
'''
main=r'''
int main(){std::mt19937 rng(40);std::array<bool,65536> trans{};
 for(size_t i=0;i<trans.size();++i)trans[i]=i%7==0;
 size_t compared=0;
 for(int scene=0;scene<40;++scene){Chunk chunk;World_Generator gen;Chunk_Light_Grid ref;
   chunk.cy=std::array<int,5>{-9,-8,0,32,33}[scene%5];int base=chunk.cy*32;
   gen.dim.has_sky_light=scene%7!=0;gen.dim.ground=scene%4!=0;bool open=scene%11==0;
   std::array<int,1024> top{};std::array<uint32_t,1024> cut{};
   for(size_t c=0;c<top.size();++c){gen.height[c]=scene%3==0?base-60:scene%3==1?base+60:base+int(rng()%65)-32;
     chunk.opaque[c]=scene%3==0?-1:int(rng()%33)-1;
     int t=gen.dim.ground?std::clamp(gen.height[c],Config::world_min_y-1,Config::world_max_y):Config::world_min_y-1;
     if(chunk.opaque[c]>=0)t=std::max(t,base+chunk.opaque[c]);top[c]=t;
     cut[c]=Generation_Sky::cutoff(t,base,-1);
   }
   std::vector<uint32_t> in;Generation_Sky::prepare(in,gen.height.data(),base,Config::world_min_y,Config::world_max_y,trans.data());
   assert(in.size()==3072);for(size_t id=0;id<65536;++id)assert(bool(in[1024+id/32]&(1u<<(id%32)))==trans[id]);
   for(size_t c=0;c<1024;++c)assert(in[c]==uint32_t(std::clamp(std::clamp(gen.height[c],-257,1024)-base+1,0,32)));
   // Preserve existing block light and preexisting sky, not only fresh zero grids.
   if(scene%2)for(int j=0;j<128;++j){int x=rng()%32,y=rng()%32,z=rng()%32;uint8_t n=rng()%15;ref.set_block(x,y,z,n);chunk.light.set_block(x,y,z,n);}
   if(gen.dim.has_sky_light){std::array<bool,6> faces{};if(open||*std::max_element(top.begin(),top.end())<base)ref.fill_sky(15,&faces);
     else if(*std::min_element(top.begin(),top.end())<base+31)for(int z=0;z<32;++z)for(int x=0;x<32;++x)for(int y=0;y<32;++y)if(base+y>=-256&&base+y<=1024&&base+y>top[z*32+x])ref.set_sky(x,y,z,15);
   }
   const bool corrupt=scene%3==2;auto gpu=cut;if(corrupt)gpu[0]=99;int old=warnings;
   init_chunk_sky_light(chunk,gen,open,scene%2?gen.height.data():nullptr,gpu);
   assert(warnings==old+int(corrupt&&gen.dim.has_sky_light&&!open));
   ref.compact();for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){assert(chunk.light.get(x,y,z)==ref.get(x,y,z));++compared;}
   assert(chunk.light.is_uniform()==ref.is_uniform());
 }
 std::cout<<"Stage40 CPU: "<<compared<<" light bytes, 40 full table packs, bounds, uniform storage, corruption fallback PASS\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    p=Path(td); f=p/'sky.cpp';f.write_text(pre+grid+stub+init+main)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),str(f),'-o',str(p/'sky')],check=True)
    subprocess.run([str(p/'sky')],check=True)
