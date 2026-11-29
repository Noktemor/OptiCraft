#!/usr/bin/env python3
"""Stage164 GPU-only terrain+hydrology->tile atlas->Stage162/161 village chain.
Actual production terrain/river compute shaders run on Mesa/EGL (controlled raw
input/compact hydrology graph). Compare placements against production C++.
No claim of Vulkan game-runtime integration or GPU ownership of the river graph.
"""
import ctypes as C
import math
import random
import struct
import subprocess
import tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
from test_vulkan_stage162_village_sites import candidate

ROOT=gl.ROOT
GL_STORAGE=0x90D2
GUARD=0x16a516a5
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u])
indirect=gl.gl('glDispatchComputeIndirect',None,[gl.ssize])
delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])

def bind(*buffers):
    for slot,b in enumerate(buffers):gl.bbase(GL_STORAGE,slot,b)

def read(b,n):
    a=C.create_string_buffer(n);gl.bind(GL_STORAGE,b);gl.getsub(GL_STORAGE,0,n,a);assert gl.err()==0;return a.raw

def bindparams(program,**values):
    gl.use(program)
    for k,v in values.items():u1ui(gl.loc(program,k.encode()),v)

def dispatch(groups_x,groups_y=1):
    gl.dispatch(groups_x,groups_y,1);gl.barrier(0x2000|0x0040);assert gl.err()==0

def guarded(size):return bytes(size)+struct.pack('<16I',*([GUARD]*16))

def pack4(a):return b''.join(struct.pack('<4i',*v) for v in a)

def unpackint(data):return list(struct.unpack('<%di'%(len(data)//4),data))

# Reuses production Structure_Placement and Village_Layout, with the EXACT
# same height/river values computed by the GPU tiles (read only for validation).
CPP=r'''
#include "world/generation/Structure_Placement.h"
#include "world/generation/River_Network.h"
#include "world/generation/Village_Layout.h"
#include "world/generation/Gpu_Village_Terrain_Bridge.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <iostream>
#include <vector>
using namespace Gpu_Village_Terrain_Bridge;
static int heights[1024],rivers[1024];
static int at(int x,int z){unsigned a=unsigned(x)&31u,b=unsigned(z)&31u;return int(b*32u+a);}
River_Network::River_Network(uint32_t seed,Height_Fn h,int sea):m_seed(seed),m_sea_level(sea),m_height(std::move(h)){}
River_Network::~River_Network()=default;
River_Network::Column River_Network::column_at(int x,int z)const{
    Column c{};c.river=rivers[at(x,z)]!=0;return c;
}
int main(){
    static_assert(sizeof(Tile)==16&&sizeof(Sample)==8);
    std::array<Tile,6> good{{{-2,-1,0,0},{-1,-1,1,0},{0,-1,2,0},{-2,0,3,0},{-1,0,4,0},{0,0,5,0}}};
    assert(valid_tiles(good));auto wrong=good;wrong[4].chunk_x=wrong[3].chunk_x;assert(!valid_tiles(wrong));
    wrong[4]=good[4];wrong[4].slot=wrong[3].slot;assert(!valid_tiles(wrong));
    wrong[4]=good[4];wrong[4].reserved=1;assert(!valid_tiles(wrong));
    PackPush pp{};SamplePush sp{};
    assert(pack(5,6,pp)&&pp.slot==5&&!pack(6,6,pp)&&!pack(0,0,pp));
    assert(sample(1,6,sp)&&sp.count==1&&!sample(0,6,sp)&&!sample(1,0,sp));
    int cx,cz,sea;unsigned seed;std::cin>>cx>>cz>>seed>>sea;
    for(int i=0;i<1024;++i)std::cin>>heights[i]>>rivers[i];
    auto h=[](int x,int z){return heights[at(x,z)];};
    River_Network river(seed,h,sea);Structure_Placement placement(seed,h,&river,sea);
    auto site=placement.village_in_cell(cx,cz);
    if(!site){std::cout<<"NONE\n";return 0;}
    auto plan=make_village_plan(seed,*site,h);
    std::cout<<"SITE "<<site->x<<' '<<site->z<<' '<<site->radius<<' '<<seed<<' '<<plan.roads.size()<<' '<<plan.buildings.size()<<'\n';
    for(auto v:plan.roads)std::cout<<v.x<<' '<<v.y<<' '<<v.z<<" 1\n";
    for(auto v:plan.buildings)std::cout<<v.entrance_world_x<<' '<<v.base_world_y<<' '<<v.entrance_world_z<<' '<<Gpu_Village_Layout::building(uint32_t(v.template_id),v.rotation)<<'\n';
}
'''

def run():
    progs={
        'terrain':gl.program('worldgen_terrain.comp',b'uniform int min_y,max_y;'),
        'river':gl.program('worldgen_river_column_resolve.comp',b'uniform int sea; uniform uint offset_x,offset_z;'),
        'pack':gl.program('worldgen_village_tile_pack.comp',b'uniform uint slot,atlas_capacity;'),
        'site':gl.program('worldgen_village_sites.comp',b'uniform uint count,phase;'),
        'site_sample':gl.program('worldgen_village_sites_sample.comp',b'uniform uint count,tile_count,atlas_capacity;'),
        'compact':gl.program('worldgen_village_compact.comp',b'uniform uint count;'),
        'layout':gl.program('worldgen_village_layout.comp',b'uniform uint count,phase;'),
        'layout_sample':gl.program('worldgen_village_layout_sample.comp',b'uniform uint count,tile_count,atlas_capacity;'),
    }
    allbuf=[]
    def buffer(slot,content):
        b=gl.buffer(slot,content);allbuf.append(b);return b
    # Actual 32x32 FP64 terrain shader output, deliberately near-flat ground.
    raw=[]
    for z in range(33):
        for x in range(33):
            raw.extend((0.,0.,0.15,0.,0.,0.008*math.sin(x/7)+0.007*math.cos(z/9),0.015*math.sin((x+z)/9),-0.5))
    rawbuf=buffer(0,struct.pack('<%dd'%len(raw),*raw))
    terrain=buffer(1,guarded(1024*64))
    bind(rawbuf,terrain);gl.use(progs['terrain'])
    gl.set_int(progs['terrain'],'min_y',-256);gl.set_int(progs['terrain'],'max_y',1024)
    dispatch(16)
    terrainraw=read(terrain,1024*64+64)
    assert unpackint(terrainraw[-64:])==[GUARD]*16
    hs=[math.floor(v[0]) for v in struct.iter_unpack('<8d',terrainraw[:-64])]
    assert min(hs)>65 and max(hs)-min(hs)<=3, (min(hs),max(hs))
    # Real regional hydrology resolve compute pass. Its *input graph* is
    # controlled here; the production game still obtains that graph from CPU.
    coarse=buffer(0,struct.pack('<%di'%(69*69),*([78]*(69*69))))
    graph=buffer(1,bytes(266*266*4))
    river=buffer(2,guarded(40*40*16))
    bind(coarse,graph,river);gl.use(progs['river']);gl.set_int(progs['river'],'sea',63)
    u1ui(gl.loc(progs['river'],b'offset_x'),0);u1ui(gl.loc(progs['river'],b'offset_z'),0)
    dispatch(25)
    riverraw=read(river,40*40*16+64)
    assert unpackint(riverraw[-64:])==[GUARD]*16
    rr=[v[1] for v in struct.iter_unpack('<4i',riverraw[:-64])]
    assert not any(rr)
    # Choose a real Stage162 candidate near a NEGATIVE coordinate origin,
    # then tile a 10x10-chunk halo containing full village footprint.
    c=(-1,-1)
    seed=next(k for k in range(1,1000) if candidate((*c,k,63,4)))
    cx,cz,radius=candidate((*c,seed,63,4))
    radius_cover=132
    tiles=[]
    for tz in range((cz-radius_cover)//32,(cz+radius_cover)//32+1):
        for tx in range((cx-radius_cover)//32,(cx+radius_cover)//32+1):tiles.append((tx,tz))
    assert len(tiles)<256
    rng=random.Random(164);slots=list(range(len(tiles)));rng.shuffle(slots)
    metadata=b''.join(struct.pack('<iiII',tx,tz,slots[i],0) for i,(tx,tz) in enumerate(tiles))
    tilebuf=buffer(2,metadata)
    atlas=buffer(2,guarded(len(tiles)*1024*8))
    status=buffer(3,guarded(4))
    bind(terrain,river,atlas,status)
    for slot in range(len(tiles)):
        bindparams(progs['pack'],slot=slot,atlas_capacity=len(tiles));dispatch(16)
    assert unpackint(read(status,68))==[0]+[GUARD]*16
    flat=unpackint(read(atlas,len(tiles)*8192+64))
    assert flat[-16:]==[GUARD]*16
    template=flat[slots[0]*2048:slots[0]*2048+2048]
    for s in slots:assert flat[s*2048:s*2048+2048]==template
    assert template[::2]==hs and template[1::2]==[0]*1024
    # Run Stage162 site pass with atlas height+river sampling, then compact,
    # Stage161 layout query -> atlas sampling -> resolution.
    cells=buffer(0,struct.pack('<iiIi',*c,seed,63))
    cand=buffer(1,guarded(16));sq=buffer(2,guarded(9*16));sr=buffer(3,guarded(9*8));accepted=buffer(4,guarded(16))
    bind(cells,cand,sq,sr,accepted)
    bindparams(progs['site'],count=1,phase=0);dispatch(1)
    assert unpackint(read(cand,16))[:3]==[cx,cz,radius]
    bind(sq,cand,tilebuf,atlas,sr,status)
    bindparams(progs['site_sample'],count=1,tile_count=len(tiles),atlas_capacity=len(tiles));dispatch(1)
    assert unpackint(read(status,4))==[0]
    got=unpackint(read(sr,9*8))
    ring=((0,0),(10,0),(-10,0),(0,10),(0,-10),(10,10),(-10,10),(10,-10),(-10,-10))
    assert got[::2]==[hs[((cz+dz)&31)*32+((cx+dx)&31)] for dx,dz in ring]
    assert got[1::2]==[0]*9
    bind(cells,cand,sq,sr,accepted)
    bindparams(progs['site'],count=1,phase=1);dispatch(1)
    assert unpackint(read(accepted,16))[:3]==[cx,cz,radius]
    compact=buffer(1,guarded(16));commands=buffer(2,guarded(24));stats=buffer(3,guarded(16))
    bind(accepted,compact,commands,stats);bindparams(progs['compact'],count=1);dispatch(1)
    assert unpackint(read(commands,24))==[8,1,1,8,1,1]
    q=buffer(1,guarded(477*48));h=buffer(3,guarded(477*20));out=buffer(3,guarded(477*16))
    bind(compact,q,h,out)
    bindparams(progs['layout'],count=1024,phase=0);gl.bind(0x90EE,commands);indirect(0);gl.barrier(0x2000|0x0040);assert gl.err()==0
    bind(q,tilebuf,atlas,h,status)
    bindparams(progs['layout_sample'],count=1024,tile_count=len(tiles),atlas_capacity=len(tiles));gl.bind(0x90EE,commands);indirect(0);gl.barrier(0x2000|0x0040);assert gl.err()==0
    assert unpackint(read(status,4))==[0]
    assert unpackint(read(h,477*20+64))[-16:]==[GUARD]*16
    bind(compact,q,h,out)
    bindparams(progs['layout'],count=1024,phase=1);gl.bind(0x90EE,commands);indirect(12);gl.barrier(0x2000|0x0040);assert gl.err()==0
    result=unpackint(read(out,477*16+64));assert result[-16:]==[GUARD]*16
    slotsout=[tuple(result[k*4:k*4+4]) for k in range(477)]
    roads=[v for v in slotsout[1:437] if v[3]]
    buildings=[v for v in [slotsout[0],*slotsout[437:]] if v[3]]
    # Production C++ CPU reference using GPU-computed terrain samples.
    with tempfile.TemporaryDirectory() as d:
        p=Path(d);(p/'ref.cpp').write_text(CPP);(p/'glm').mkdir()
        (p/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 {float x,y,z,w;constexpr vec4(float a=0):x(a),y(a),z(a),w(a){} };}\n')
        exe=p/'ref'
        subprocess.run(['g++','-std=c++20','-O1','-UNDEBUG','-fsanitize=undefined','-fno-sanitize-recover=all',
            '-I',str(p),'-I',str(ROOT/'src'),str(p/'ref.cpp'),
            str(ROOT/'src/world/generation/Structure_Placement.cpp'),
            str(ROOT/'src/world/generation/Village_Layout.cpp'),'-pthread','-o',str(exe)],check=True)
        data=' '.join(map(str,(*c,seed,63)))+'\n'+'\n'.join(f'{v} 0' for v in hs)+'\n'
        lines=iter(subprocess.check_output([str(exe)],input=data.encode()).decode().splitlines())
    head=next(lines).split();assert head[0]=='SITE',head
    ex,ez,er,es,nroads,nbuildings=map(int,head[1:]);assert (ex,ez,er,es)==(cx,cz,radius,seed)
    expected_roads=[tuple(map(int,next(lines).split())) for _ in range(nroads)]
    expected_buildings=[tuple(map(int,next(lines).split())) for _ in range(nbuildings)]
    assert roads==expected_roads,(len(roads),len(expected_roads),roads[:4],expected_roads[:4])
    assert buildings==expected_buildings,(len(buildings),len(expected_buildings),buildings[:4],expected_buildings[:4])
    # Negative floor division seam: direct site sampling over [-1,0] boundary.
    # Missing tiles MUST set status bit rather than return a fake terrain height.
    missing_query=buffer(0,pack4([(19999,19999,0,0)]*9))
    active=buffer(1,struct.pack('<4i',19999,19999,72,1))
    missed=buffer(4,guarded(9*8))
    empty_status=buffer(5,guarded(4))
    bind(missing_query,active,tilebuf,atlas,missed,empty_status)
    bindparams(progs['site_sample'],count=1,tile_count=len(tiles),atlas_capacity=len(tiles));dispatch(1)
    assert unpackint(read(empty_status,4))==[1]
    assert unpackint(read(missed,9*8))==[-2147483647,-1]*9
    # Disabled candidates do not require terrain tiles (no false missing flag).
    inactive=buffer(1,bytes(16));clean=buffer(5,guarded(4))
    bind(missing_query,inactive,tilebuf,atlas,missed,clean)
    bindparams(progs['site_sample'],count=1,tile_count=len(tiles),atlas_capacity=len(tiles));dispatch(1)
    assert unpackint(read(clean,4))==[0]
    # Missing ground invalidates layout, including all house corners; no int abs overflow.
    badq=bytearray(477*48)
    struct.pack_into('<4i',badq,0,19999,19999,14,0)
    struct.pack_into('<4i',badq,48,0,0,1,0) # valid road, missing center
    badquery=buffer(0,bytes(badq));badh=buffer(3,guarded(477*20));badflag=buffer(4,guarded(4))
    bind(badquery,tilebuf,atlas,badh,badflag)
    bindparams(progs['layout_sample'],count=1,tile_count=len(tiles),atlas_capacity=len(tiles));dispatch(8)
    assert unpackint(read(badflag,4))==[2]
    assert unpackint(read(badh,4))==[-2147483647]
    bind(compact,badquery,badh,out)
    bindparams(progs['layout'],count=1,phase=1);dispatch(8)
    assert unpackint(read(out,16))==[0]*4
    assert gl.err()==0
    # Production river resolver reports lakes in .w (river .y is zero).
    # River_Network::column_at still reports river=true for a lake, and the
    # village bridge MUST reject lakes rather than silently place houses there.
    graph2=bytearray(266*266*4)
    # 32x32 region interior starts at (5,5) of the 266x266 compact graph.
    struct.pack_into('<I',graph2,(5*266+18)*4,0x10000|75) # lake at pixel (13,0)
    struct.pack_into('<I',graph2,(23*266+23)*4,2)  # wide river at (18,18)
    wet_graph=buffer(1,bytes(graph2))
    wet_resolved=buffer(2,guarded(40*40*16))
    bind(coarse,wet_graph,wet_resolved)
    gl.use(progs['river']);gl.set_int(progs['river'],'sea',63)
    u1ui(gl.loc(progs['river'],b'offset_x'),0);u1ui(gl.loc(progs['river'],b'offset_z'),0)
    dispatch(25)
    wr=unpackint(read(wet_resolved,40*40*16))
    lake=(4*40+17)*4
    assert wr[lake+1]==0 and wr[lake+3]==1,wr[lake:lake+4]
    wetatlas=buffer(2,guarded(8192));wetstatus=buffer(3,guarded(4))
    bind(terrain,wet_resolved,wetatlas,wetstatus)
    bindparams(progs['pack'],slot=0,atlas_capacity=1);dispatch(16)
    packed=unpackint(read(wetatlas,8192+64))
    assert packed[-16:]==[GUARD]*16
    assert packed[13*2:13*2+2]==[hs[13],1],packed[13*2:13*2+2]
    assert packed[(18*32+18)*2+1]==1
    assert unpackint(read(wetstatus,4))==[0]
    # Invalid source data cannot be certified as a valid village tile.
    corrupt=bytearray(read(wet_resolved,40*40*16)[:-64]);struct.pack_into('<i',corrupt,(4*40+17)*16+4,2)
    corruptriver=buffer(1,bytes(corrupt));badpixels=buffer(2,guarded(8192));badstatus=buffer(3,guarded(4))
    bind(terrain,corruptriver,badpixels,badstatus)
    bindparams(progs['pack'],slot=0,atlas_capacity=1);dispatch(16)
    assert unpackint(read(badstatus,4))==[4]
    assert unpackint(read(badpixels,8192))[13*2:13*2+2]==[-2147483647,-1]
    for b in allbuf:delete(1,C.byref(b))
    print(f'Stage164: {len(tiles)} GPU atlas tile slots from ONE repeated upstream tile, {len(tiles)*1024} packed samples, 9 site samples, 477 layout slots; {len(roads)} roads, {len(buildings)} buildings match production CPU; missing, negative coordinates, sentinels, indirect chain, UBSan PASS')

if __name__=='__main__':run()
