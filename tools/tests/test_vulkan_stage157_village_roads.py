#!/usr/bin/env python3
"""Stage157: live road-template capture, CPU fallback and production GPU overlay.

Actual Tree_Pack/Structure_Pack, actual C++ CSR compiler and GLSL via Mesa/EGL.
The CPU reference is the original 3x3x5 ordered road loop, with varied
metadata, overlapping roads, chunk/world-edge clipping and instance overflow.
"""
import ctypes as C
from pathlib import Path
import struct, subprocess, tempfile

root=Path(__file__).resolve().parents[2]
helper=Path(__file__).with_name('test_vulkan_stage38_overlay_packet.py')
exec(helper.read_text().split('# Actual production C++ compiler')[0],globals())

cpp=r'''
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include <cassert>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <random>
#include <cstring>
using namespace Gpu_Tree_Overlay;
int main(int argc,char**argv){
    int scene=std::stoi(argv[1]);std::mt19937 rng(0x157caffeu + unsigned(scene));
    const auto catalog=catalog_words();assert(!catalog.empty());
    CatalogRange r{};assert(catalog_range(catalog,road_template,r));
    assert(r.stride==3u&&(r.end-r.begin)==135u);
    assert(total_templates==597u&&record_offset==range_offset+total_templates*2u);
    int cx=scene==1?-13:scene==2?8:scene==3?-7:scene==4?0:1;
    int cy=scene==3?32:scene==4?-8:2;
    int cz=scene==1?-9:scene==2?-8:scene==3?13:0;
    std::vector<uint32_t> normal,marked;
    std::vector<Instance> instances;
    std::vector<Selection> selections;
    Generation_Overlay ref(cx,cy,cz,normal),gpu(cx,cy,cz,marked,&instances,&selections);
    uint32_t clipped=0,accepted=0,rejected=0;
    const auto bounds=[&](int x,int y,int z){return x>=0&&x<32&&y>=0&&y<32&&z>=0&&z<32&&
        int64_t(cy)*32+y>=Config::world_min_y&&int64_t(cy)*32+y<=Config::world_max_y;};
    auto original=[&](int wx,int wy,int wz,Generation_Overlay& output){
        for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx)for(int dy=0;dy<=4;++dy){
            int x=wx+dx-cx*32,y=wy+dy-cy*32,z=wz+dz-cz*32;
            if(bounds(x,y,z))output.set_block(x,y,z,dy==0?Block_Types::Stone:Block_Types::Air);
        }
    };
    auto common=[&](int n){for(int i=0;i<n;++i){
        int x=int(rng()%32),y=int(rng()%32),z=int(rng()%32);
        auto block=Block_Types(rng()%14);uint8_t meta=rng()%255;
        ref.set_block(x,y,z,block);gpu.set_block(x,y,z,block);
        ref.set_meta(x,y,z,meta);gpu.set_meta(x,y,z,meta);
    }};
    // Separate disjoint streets and overlapping entries, including heights
    // which clip against world boundaries and two different chunk borders.
    unsigned n=scene==5?170:scene==0?24:62;
    for(unsigned i=0;i<n;++i){
        if(i%13==0)common(5);
        int lx=i%7==0?-1:i%9==0?31:(scene==5?10+int(i%7):int(rng()%32));
        int lz=i%11==0?32:i%5==0?0:(scene==5?12+int(i%7):int(rng()%32));
        int ly=i%3==0?0:i%3==1?31:int(rng()%32);
        if(scene==3)ly=0;
        if(scene==4)ly=0;
        int wx=cx*32+lx,wy=cy*32+ly,wz=cz*32+lz;
        bool captured=gpu.capture_road(wx,wy,wz);
        if(captured)++accepted;else{++rejected;original(wx,wy,wz,gpu);}
        original(wx,wy,wz,ref);
        clipped+=uint32_t(lx<0||lx>=32||lz<0||lz>=32||ly+4>=32);
        if(i%17==0)common(13); // later writes can replace road air and stone
    }
    assert(accepted>0);assert(selections.empty());
    if(scene==5)assert(rejected==0); // Stage158: previously fell back after 128 road instances
    std::vector<uint32_t> base(16384),meta(8192),goldB,goldM;
    for(auto &w:base)w=uint32_t(rng()%4==0?5:0)|(uint32_t(rng()%4==0?5:0)<<16);
    for(auto &w:meta)w=0u; // generated certified Base has zero metadata
    goldB=base;goldM=meta;
    Generation_Overlay_Packet reference;assert(reference.compile(normal));
    for(auto t:reference.tasks) Generation_Overlay_Packet::apply(
        std::span<const uint32_t>(reference.commands).subspan(t.begin,t.end-t.begin),
        goldB[2*t.group],goldB[2*t.group+1],goldM[t.group]);
    Gpu_Overlay_Work work;assert(work.prepare_certified_snapshot(0,marked,instances,selections));
    Gpu_Overlay_Work expanded;assert(work.expand_tree_snapshot(catalog,expanded));
    auto fbB=base,fbM=meta;
    for(auto t:expanded.packet.tasks)Generation_Overlay_Packet::apply(
        std::span<const uint32_t>(expanded.packet.commands).subspan(t.begin,t.end-t.begin),
        fbB[2*t.group],fbB[2*t.group+1],fbM[t.group]);
    if(goldB!=fbB||goldM!=fbM){
       for(unsigned i=0;i<goldB.size();++i)if(goldB[i]!=fbB[i]){std::cerr<<"SCENE "<<scene<<" BLOCK "<<i<<" cpu "<<std::hex<<goldB[i]<<" marker "<<fbB[i]<<std::dec<<"\n";break;}
       for(unsigned i=0;i<goldM.size();++i)if(goldM[i]!=fbM[i]){std::cerr<<"SCENE "<<scene<<" META "<<i<<" cpu "<<std::hex<<goldM[i]<<" marker "<<fbM[i]<<std::dec<<"\n";break;}
       unsigned g=694;
       for(auto task:reference.tasks)if(task.group==g){std::cerr<<"RAW GROUP 694 ";for(unsigned j=task.begin;j<task.end;++j)std::cerr<<std::hex<<reference.commands[j]<<" ";std::cerr<<std::dec<<"\n";}
       for(auto task:expanded.packet.tasks)if(task.group==g){std::cerr<<"EXPANDED GROUP 694 ";for(unsigned j=task.begin;j<task.end;++j)std::cerr<<std::hex<<expanded.packet.commands[j]<<" ";std::cerr<<std::dec<<"\n";}
       std::abort();
    }
    // Reject corrupted road handle or conditional-air structure marker.
    auto bad=work;
    for(auto& op:bad.packet.commands)if(marker(op)) {op|=air_flag;break;}
    assert(!bad.valid_certified_snapshot_input());
    std::vector<uint32_t> cmd(range_offset+catalog.size(),0xdeadbeefu);
    std::copy(work.packet.commands.begin(),work.packet.commands.end(),cmd.begin());
    std::memcpy(cmd.data()+instance_offset,work.trees.data(),work.trees.size()*sizeof(Instance));
    std::copy(catalog.begin(),catalog.end(),cmd.begin()+range_offset);
    std::ofstream f(argv[2],std::ios::binary);
    std::array<uint32_t,8> header{uint32_t(work.packet.tasks.size()),uint32_t(cmd.size()),uint32_t(instances.size()),
       uint32_t(normal.size()),uint32_t(marked.size()),accepted,rejected,clipped};
    auto wr=[&](auto const& a){f.write(reinterpret_cast<const char*>(a.data()),a.size()*sizeof(a[0]));};
    wr(header);wr(work.packet.tasks);wr(cmd);wr(base);wr(meta);wr(goldB);wr(goldM);
    assert(f.good());
}
'''
with tempfile.TemporaryDirectory() as td:
    d=Path(td);(d/'test.cpp').write_text(cpp);(d/'glm').mkdir();
    (d/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 {float x,y,z,w;constexpr vec4(float a=0):x(a),y(a),z(a),w(a){} };}\n')
    subprocess.run(['g++','-std=c++20','-O1','-fsanitize=undefined','-fno-sanitize-recover=all','-UNDEBUG',
                    '-I'+str(root/'src'),'-I'+str(d),str(d/'test.cpp'),
                    str(root/'src/world/generation/Tree_Pack.cpp'),str(root/'src/world/generation/Structure_Pack.cpp'),
                    '-o',str(d/'test')],check=True)
    totals=[0]*4
    for scene in range(6):
        subprocess.run([str(d/'test'),str(scene),str(d/'out')],cwd=root,check=True)
        binary=(d/'out').read_bytes();data=list(struct.unpack('<%dI'%(len(binary)//4),binary));off=0
        def take(n):
            global off
            r=data[off:off+n];assert len(r)==n;off+=n;return r
        n,ncmd,ni,raw,marked,accepted,rejected,clipped=take(8)
        tasks=take(n*3);cmd=take(ncmd);base=take(16384);meta=take(8192);expectedB=take(16384);expectedM=take(8192)
        assert off==len(data)
        # Production shader dispatches each owner, with real catalog references.
        bo,mo=5,9;sentinel=0xdeadbeef
        buffers=[buffer(0,[sentinel]*bo+base+[sentinel]*4),buffer(1,[sentinel]*mo+meta+[sentinel]*4),
                 buffer(2,tasks or [0]),buffer(3,cmd),buffer(4,[sentinel]*(n+4))]
        for name,value in [('taskCount',n),('blockBase',bo),('metaBase',mo)]:
            u1ui(loc(prog,name.encode()),value)
        dispatch((n+63)//64+1,1,1);barrier(0x2000|0x0200);assert err()==0
        assert read(buffers[0],bo+16384+4)==[sentinel]*bo+expectedB+[sentinel]*4,scene
        assert read(buffers[1],mo+8192+4)==[sentinel]*mo+expectedM+[sentinel]*4,scene
        assert read(buffers[4],n+4)[n:]==[sentinel]*4
        for b in buffers:delete(1,C.byref(b))
        totals[0]+=raw;totals[1]+=marked;totals[2]+=accepted;totals[3]+=rejected
        print(f'Scene {scene}: CPU commands={raw}, GPU commands={marked}, road instances={ni}, GPU-captured={accepted}, CPU fallback={rejected}, clipping={clipped}, exact GPU blocks/meta PASS',flush=True)
    print(f'Stage157 roads: {totals[0]} raw -> {totals[1]} GPU command words; {totals[2]} GPU road tiles, {totals[3]} CPU fallback; 196608 GPU voxel/meta checks PASS')
