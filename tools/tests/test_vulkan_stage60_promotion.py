#!/usr/bin/env python3
"""Production palette/light reconstruction and promotion adapter under UBSan.
World/registry/stream are stubs; committed/queued stream checks run in Stage5 mock.
"""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[2]
h=(root/'src/world/chunks/Chunk.h').read_text()
cpp=(root/'src/world/chunks/Chunk.cpp').read_text()
def cut(s,a,b):
    start=s.index(a);return s[start:s.index(b,start)]
pre=r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <vector>
#include "utils/configs/Config_World.h"
#include "world/generation/Generation_Light_Propagation.h"
using Block_ID=uint16_t;
enum class Block_Types:Block_ID {Air=0};
constexpr size_t k_max_block_types=65536;
enum class Dimension_Id:uint16_t {Overworld,Other};
struct World_Generator {Dimension_Id get_dimension_id()const{return Dimension_Id::Other;}};
struct Block_Registry {
    std::array<bool,65536> table{};
    Block_Registry(){for(size_t i=0;i<table.size();++i)table[i]=i%3!=1;}
    static Block_Registry& get_instance(){static Block_Registry r;return r;}
    const bool* sky_transparent_table() const{return table.data();}
    bool is_known(Block_ID id) const{return id!=65535 && id!=60000;}
};
'''
stub=r'''
struct Chunk {
    int m_chunk_x,m_chunk_y,m_chunk_z; Dimension_Id m_dimension;
    Chunk_Block_Grid m_blocks; Chunk_Light_Grid m_block_light;
    std::array<int,32> m_layer_block_count{};
    std::array<int8_t,1024> m_column_top_opaque{};
    bool modified=false; unsigned dirty=0;
    Chunk(int x,int y,int z,const World_Generator& g):m_chunk_x(x),m_chunk_y(y),m_chunk_z(z),m_dimension(g.get_dimension_id()){}
    void recalculate_metadata();
    void mark_mesh_dirty(){++dirty;}
    void mark_modified(){modified=true;}
    static std::unique_ptr<Chunk> from_resident_words(int,int,int,Dimension_Id,const World_Generator&,
        std::span<const uint32_t>,std::span<const uint32_t>,std::span<const uint32_t>);
};
namespace OptiCraft::Vulkan {
struct ChunkKey {int32_t dimension,x,y,z; bool operator==(const ChunkKey&)const=default;};
struct VulkanChunkStreamGpu {
    struct ResidentReadback {struct {ChunkKey key;} source; std::array<std::vector<uint32_t>,3> words;};
    mutable unsigned checks=0; unsigned validChecks=2;
    bool residentReadbackQuiescent(const ResidentReadback&)const{return ++checks<=validChecks;}
};
}
'''
main=r'''
int main(){
 using namespace OptiCraft::Vulkan;
 constexpr size_t N=32768;
 std::mt19937 rng(60);World_Generator gen;
 for(unsigned scene=0;scene<32;++scene){
    VulkanChunkStreamGpu stream;
    VulkanChunkStreamGpu::ResidentReadback r{{{1,-7,2,-3}}, {}};
    for(unsigned k=0;k<3;++k){
        auto& v=r.words[k];v.resize(scene&(1u<<k)?(k==0?N/2:N/4):1);
        for(auto& w:v){
            if(k==0)w=uint32_t(rng()%59999)|(uint32_t(rng()%59999)<<16);
            else w=rng();
        }
        if(scene&8)std::fill(v.begin(),v.end(),k==0?0x00010001u:k==1?0u:0xf7f7f7f7u);
        if(scene&16 && !(scene&8))std::fill(v.begin(),v.end(),k==0?0xfffe0000u:k==1?0x01020304u:0xf001234eu);
    }
    auto c=prepareResidentChunkPromotion(stream,r,r.source.key,gen);
    assert(c&&c->modified&&c->dirty==1&&c->m_chunk_x==-7&&c->m_chunk_y==2&&c->m_chunk_z==-3);
    assert(stream.checks==2);
    std::array<int,32> counts{};std::array<int8_t,1024> heights{};heights.fill(-1);
    auto value=[&](unsigned k,size_t i){auto& v=r.words[k];unsigned lanes=k==0?2:4,bits=k==0?16:8;
        return (v[v.size()==1?0:i/lanes]>>((i%lanes)*bits))&((1u<<bits)-1);};
    for(size_t i=0;i<N;++i){int x=i%32,z=i/32%32,y=i/1024;
        auto id=value(0,i);assert(Block_ID(c->m_blocks.get(x,y,z))==id);
        assert(c->m_blocks.get_meta(x,y,z)==value(1,i));
        assert(c->m_block_light.get(x,y,z)==value(2,i));
        counts[y]+=id!=0;if(id%3==1)heights[i%1024]=y;
    }
    assert(c->m_layer_block_count==counts&&c->m_column_top_opaque==heights);
    assert(c->m_blocks.is_uniform()==bool(scene&8));assert(c->m_block_light.is_uniform()==bool(scene&8));
    // Reject malformed payloads without modifying any previously returned chunk.
    for(unsigned k=0;k<3;++k){auto bad=r;bad.words[k].resize(0);stream.checks=0;assert(!prepareResidentChunkPromotion(stream,bad,r.source.key,gen));
        bad.words[k].resize(2);stream.checks=0;assert(!prepareResidentChunkPromotion(stream,bad,r.source.key,gen));}
    auto bad=r;bad.words[0][0]=0xffff0000u;stream.checks=0;assert(!prepareResidentChunkPromotion(stream,bad,r.source.key,gen));
    bad=r;bad.source.key.dimension=0;stream.checks=0;assert(!prepareResidentChunkPromotion(stream,bad,bad.source.key,gen));
    bad=r;bad.source.key.x=INT32_MAX;stream.checks=0;assert(!prepareResidentChunkPromotion(stream,bad,bad.source.key,gen));
    auto wrong=r.source.key;++wrong.z;stream.checks=0;assert(!prepareResidentChunkPromotion(stream,r,wrong,gen)&&stream.checks==0);
    for(unsigned allowed:{0u,1u}){stream.checks=0;stream.validChecks=allowed;assert(!prepareResidentChunkPromotion(stream,r,r.source.key,gen));}
 }
 Chunk_Light_Grid grid;assert(grid.assign_resident_words(std::array<uint32_t,1>{0xf7f7f7f7u}));
 assert(!grid.assign_resident_words({})&&grid.get(31,31,31)==0xf7);
 std::cout<<"Stage60: 1048576 voxel triples, 1024 layer counts, 32768 heightmap entries; malformed/unknown/dimension/coordinate/stale rejection PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)
    # Compile the actual inline promotion adapter with deliberately small stubs.
    for f in ('rendering/vulkan/streaming/VulkanChunkStreamGpu.h','world/chunks/Chunk.h'):
        q=p/f;q.parent.mkdir(parents=True,exist_ok=True);q.write_text('#pragma once\n')
    code=pre+cut(h,'class Chunk_Block_Grid {','using Chunk_Neighbor_Lookup')+stub+cut(cpp,'void Chunk_Block_Grid::apply_bits(','Chunk::Chunk(')+cut(cpp,'void Chunk::recalculate_metadata()','// Строит карту высот')+cut(cpp,'std::unique_ptr<Chunk> Chunk::from_resident_words(','// ---------------------------------------------------------------------------\n//  Подготовка меша')+'\n#include "rendering/vulkan/streaming/ResidentChunkPromotion.h"\n'+main
    (p/'test.cpp').write_text(code)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(p),'-I',str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
