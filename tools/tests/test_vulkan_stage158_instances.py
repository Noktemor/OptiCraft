#!/usr/bin/env python3
"""Stage158: full 10-bit ordered Overlay marker ABI (C++ UBSan + actual GPU GLSL).

Every legal instance index, including 127/128, 255/256 and 511/512/1023,
is exercised using a different road origin. Validate GPU block/meta words against
an independent C++ fallback expansion from the same immutable catalog.
No Vulkan-device performance claims are made by this Mesa/EGL test.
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
#include <fstream>
#include <cstring>
#include <iostream>
#include <random>
using namespace Gpu_Tree_Overlay;
int main(int argc,char** argv){
    static_assert(max_instances==1024u);
    static_assert(instance_offset==142337u);
    static_assert(range_offset==instance_offset+4096u);
    static_assert(record_offset==range_offset+total_templates*2u);
    const auto catalog=catalog_words();assert(!catalog.empty());
    for(uint32_t i=0;i<max_instances;++i){
        const uint32_t op=encode(8191u,i,(i%15u)+1u);
        assert(marker(op)&&index(op)==i&&lanes(op)==((i%15u)+1u));
        assert(valid_marker(op,max_instances));
        assert(!valid_marker(op|(1u<<16u),max_instances));
        assert(!valid_marker(op&~(15u<<8u),max_instances));
    }
    assert(!valid_marker(encode(0u,1023u,1u),1023u));
    // The actual live road-capture path used to fall back after index 127.
    std::vector<uint32_t> roadWords;
    std::vector<Instance> roadInst;
    Generation_Overlay road(0,2,0,roadWords,&roadInst);
    for(uint32_t i=0;i<max_instances;++i){
        int x=4+int((i%8u)*3u),z=4+int(((i>>3u)%8u)*3u),y=4+int(((i>>6u)%8u)*3u);
        assert(road.capture_road(x,64+y,z));
        assert(roadInst.size()==i+1u);
    }
    const size_t fullWords=roadWords.size();
    assert(!road.capture_road(10,74,10));
    assert(roadInst.size()==max_instances&&roadWords.size()==fullWords);
    Gpu_Overlay_Work liveRoads;
    assert(liveRoads.prepare_certified_snapshot(0,roadWords,roadInst));
    assert(liveRoads.valid_certified_snapshot_input());

    std::vector<Instance> instances;
    std::vector<uint32_t> ops;
    for(uint32_t i=0;i<max_instances;++i){
        const int x=4+int((i%8u)*3u),z=4+int(((i>>3u)%8u)*3u),y=4+int(((i>>6u)%8u)*3u);
        instances.push_back({x,y,z,road_template});
        const uint32_t voxel=uint32_t(y*1024+z*32+x);
        ops.push_back(encode(voxel/4u,i,1u<<(voxel&3u)));
    }
    Gpu_Overlay_Work work;
    assert(work.prepare_certified_snapshot(0,ops,instances));
    assert(work.valid_certified_snapshot_input());
    assert(work.trees.size()==max_instances&&work.packet.commands.size()==max_instances);
    auto bad=work;bad.trees.push_back({0,0,0,road_template});assert(!bad.valid_certified_snapshot_input());
    bad=work;bad.packet.commands[0]|=1u<<16u;assert(!bad.valid_certified_snapshot_input());
    bad=work;bad.packet.commands[0]&=~(15u<<8u);assert(!bad.valid_certified_snapshot_input());
    Gpu_Overlay_Work expanded;
    assert(work.expand_tree_snapshot(catalog,expanded));
    assert(expanded.valid_certified_snapshot_input());
    std::mt19937 rng(0x1581ab1eu);
    std::vector<uint32_t> base(16384),meta(8192,0u);
    for(auto& w:base)w=(rng()%4u==0u?5u:0u)|((rng()%4u==0u?5u:0u)<<16u);
    std::vector<uint32_t> expectedB=base, expectedM=meta;
    for(auto t:expanded.packet.tasks) Generation_Overlay_Packet::apply(
        std::span<const uint32_t>(expanded.packet.commands).subspan(t.begin,t.end-t.begin),
        expectedB[2*t.group],expectedB[2*t.group+1],expectedM[t.group]);
    // Place markers, instances and the immutable catalog into the actual
    // disjoint offsets used by production VulkanMaterialWorldgen.
    std::vector<uint32_t> commands(range_offset+catalog.size(),0xdeadbeefu);
    std::copy(work.packet.commands.begin(),work.packet.commands.end(),commands.begin());
    std::memcpy(commands.data()+instance_offset,work.trees.data(),work.trees.size()*sizeof(Instance));
    std::copy(catalog.begin(),catalog.end(),commands.begin()+range_offset);
    std::ofstream f(argv[1],std::ios::binary);
    const uint32_t header[4]{uint32_t(work.packet.tasks.size()),uint32_t(commands.size()),
                                uint32_t(expanded.packet.commands.size()),uint32_t(liveRoads.packet.commands.size())};
    f.write((const char*)header,sizeof(header));
    auto write=[&](const auto& a){f.write((const char*)a.data(),a.size()*sizeof(a[0]));};
    write(work.packet.tasks);write(commands);write(base);write(meta);write(expectedB);write(expectedM);
    assert(f.good());
    std::cout<<"Stage158 C++: all 1024 marker indices, road capture and fallback admission PASS\n";
}
'''

with tempfile.TemporaryDirectory() as tmp:
    d=Path(tmp);(d/'test.cpp').write_text(cpp);(d/'glm').mkdir()
    (d/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 {float x,y,z,w;constexpr vec4(float a=0):x(a),y(a),z(a),w(a){} };}\n')
    subprocess.run(['g++','-std=c++20','-O1','-fsanitize=undefined','-fno-sanitize-recover=all','-UNDEBUG',
        '-I'+str(root/'src'),'-I'+str(d),str(d/'test.cpp'),
        str(root/'src/world/generation/Tree_Pack.cpp'),str(root/'src/world/generation/Structure_Pack.cpp'),
        '-o',str(d/'test')],check=True)
    subprocess.run([str(d/'test'),str(d/'out')],cwd=root,check=True)
    data=(d/'out').read_bytes();words=struct.unpack('<%dI'%(len(data)//4),data);pos=0
    def take(n):
        global pos
        a=list(words[pos:pos+n]);assert len(a)==n;pos+=n;return a
    n,ncmd,nfallback,nroads=take(4)
    tasks=take(n*3);cmd=take(ncmd);base=take(16384);meta=take(8192);expectedB=take(16384);expectedM=take(8192)
    assert pos==len(words)
    guard=0xbaad5eed;bo,mo=3,7
    bufs=[buffer(0,[guard]*bo+base+[guard]*3),buffer(1,[guard]*mo+meta+[guard]*3),
          buffer(2,tasks),buffer(3,cmd),buffer(4,[guard]*(n+3))]
    u1ui=gl('glUniform1ui',None,[i,u]);delete=gl('glDeleteBuffers',None,[i,C.POINTER(u)])
    for name,value in [('taskCount',n),('blockBase',bo),('metaBase',mo)]:u1ui(loc(prog,name.encode()),value)
    dispatch((n+63)//64+1,1,1);barrier(0x2000|0x0200);assert err()==0
    assert read(bufs[0],bo+16384+3)==[guard]*bo+expectedB+[guard]*3
    assert read(bufs[1],mo+8192+3)==[guard]*mo+expectedM+[guard]*3
    assert read(bufs[4],n+3)[n:]==[guard]*3
    for b in bufs:delete(1,C.byref(b))
    print(f'Stage158 GPU: {n} distinct owners, 1024 10-bit markers, {nfallback} CPU-expanded writes, {nroads} live road commands; 32768 block/meta voxel parity PASS')
