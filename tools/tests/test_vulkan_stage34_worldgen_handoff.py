#!/usr/bin/env python3
"""Execute production CPU chunk-build and worker packet admission bodies under UBSan.
The stub terrain oracle and queue do not exercise actual GPU submission or game threads.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
src = (root / 'src/world/generation/World_Generator.cpp').read_text()
manager = (root / 'src/world/chunks/Chunk_Manager.cpp').read_text()
header = (root / 'src/world/chunks/Chunk_Manager.h').read_text()

def extract(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]

impl = extract(src, 'void World_Generator::generate_prepared_chunk_impl(', '\nuint8_t World_Generator::generation_region_missing_parts_for_chunk')
submit = extract(manager, 'bool Chunk_Manager::try_submit_gpu_column(', '\nvoid Chunk_Manager::publish_gpu_batch')
packet_types = extract(header, '    struct Gpu_Column_Input {', '    struct Region_Prep_Job {')
pre = r'''
#include "world/generation/Gpu_Material_Result.h"
#include "world/generation/Gpu_Worldgen_Data.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include "world/generation/Gpu_Overlay_Reference.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <string_view>
#define OC_ZONE(x) ((void)0)
#define OPTICRAFT_VULKAN_GAME_MIRROR 1
namespace Config { constexpr int chunk_size=32,chunk_height=32,world_min_y=-256,world_max_y=1024,world_min_chunk_y=-8; }
using Block_ID=uint16_t;
enum class Block_Types:Block_ID {Air,Stone,Water,Grass,Cloud_Stone,Mantle_Stone};
enum class Terrain_Mode {Noise,Flat,End,Nether,Void};
using Cave_Kind=int;
struct River_Network { using Column=int; };
struct Chunk_Block_Grid {std::array<Block_ID,32768> ids{}; void assign_flat(const Block_ID* p){std::copy_n(p,ids.size(),ids.begin());}};
struct Chunk {std::array<int,32> counts{}; void set_layer_block_counts(const std::array<int,32>& c){counts=c;}};
struct Dimension {Terrain_Mode terrain=Terrain_Mode::Noise;bool sky_islands=true,rivers=true;Block_Types flat_block_at(int y) const {return y<0?Block_Types::Stone:Block_Types::Air;}};
class World_Generator {
public:
    struct Prepared_Column {
        static constexpr size_t Layer=1024,Voxels=32768;
        int chunk_x=-3,chunk_z=4;
        std::vector<int> chunk_ys{0,6,-8,33};
        Terrain_Mode terrain=Terrain_Mode::Noise;
        bool need_ground_columns=true, any_sky_range=true, need_caves=true;
        std::array<int,1024> columns{},solid_top{},river_columns{},subsurface_coordinates{};
        std::vector<Cave_Kind> cave_flat=std::vector<Cave_Kind>(4*Voxels);
        Gpu_Material_Result gpu_base,gpu_materials;
    };
    Dimension dimension; Dimension* m_dimension=&dimension;
    mutable int calls=0,packed=0,extracted=0,floor_calls=0;
    int end_column_shape(int,int) const {return 0;}
    using End_Column_Shape=int;
    Block_Types end_column_block(int,int) const {return Block_Types::Air;}
    Block_Types dimension_block(int,int,int) const {return Block_Types::Air;}
    bool sky_island_block(int x,int y,int z) const {return y>=200 && y<=202 && ((x+z)%3==0);}
    Block_Types block_in_column(int,int x,int y,int z,const int*,const int*,const int*,double,Block_Types) const {
        ++calls; if(y==Config::world_min_y) ++floor_calls; return (x+y+z)%5==0?Block_Types::Air:((x+z)%3==0?Block_Types::Water:Block_Types::Stone);
    }
    void generate_prepared_chunk_impl(const std::shared_ptr<Prepared_Column>&,size_t,Chunk_Block_Grid&,Chunk*) const;
    bool extract_gpu_material_columns(const std::shared_ptr<Prepared_Column>&,std::array<Gpu_Material_Column,1024>& out,std::vector<int>& ys,std::vector<size_t>& idx,int& x,int& z) const {
        ++extracted;out[0].surface_height=123.5;ys={0,-8};idx={0,2};x=-3;z=4;return true;
    }
    bool extract_gpu_base_region(const std::shared_ptr<Prepared_Column>&,const std::vector<size_t>&,std::array<Gpu_Material_Column,1024>& out,Gpu_Base_Region& r) const {
        ++packed;r.reset(2,63,2);out[0].padding=1;return true;
    }
};
class Chunk_Manager {
public:
    struct Chunk_Build_Job {struct {struct {int x=12,z=15;} position;} job;};
'''
post = r'''
    std::atomic<bool> m_vulkan_primary_worker{true},m_vk_worldgen_ready{true},m_gpu_disabled{false};
    std::atomic<int> m_gpu_player_x{0},m_gpu_player_z{0};
    std::atomic<size_t> m_gpu_inflight{0};
    std::mutex m_job_mutex,m_gpu_queue_mutex;std::deque<Gpu_Batch> m_gpu_pending;
    bool m_stop_workers=false;uint64_t m_generation_id=0;
    bool try_submit_gpu_column(Gpu_Batch&&,const World_Generator&);
};
'''
main = r'''
int main(){
    using R=Gpu_Material_Result;using B=Block_Types;
    World_Generator g;
    auto p=std::make_shared<World_Generator::Prepared_Column>();
    p->solid_top.fill(500);
    for(size_t k=0;k<p->solid_top.size();++k) if(k%11==0)p->solid_top[k]=-300;
    std::array<Chunk_Block_Grid,4> oracle{};
    std::array<Chunk,4> owners{};
    for(size_t i=0;i<4;++i)g.generate_prepared_chunk_impl(p,i,oracle[i],&owners[i]);
    for(size_t i=0;i<4;++i)for(size_t y=0;y<32;++y){
        int count=0;for(size_t k=0;k<1024;++k)count+=oracle[i].ids[y*1024+k]!=0;
        assert(owners[i].counts[y]==count);
    }
    assert(owners[2].counts[0]==1024 && g.floor_calls==0);
    for(size_t k=0;k<1024;++k)assert(oracle[2].ids[k]==uint16_t(B::Mantle_Stone));
    // Feed exact base values except mantle (CPU finalization must overwrite it), sparse
    // fallback markers, intentionally incorrect sky IDs, and invalid world layers.
    std::vector<uint32_t> words(4*R::words_per_chunk);
    for(size_t i=0;i<4;++i)for(size_t k=0;k<R::voxels;++k){
        uint32_t v=oracle[i].ids[k];
        if(i==2&&k<1024)v=0;
        if(i==1&&k/1024>=8)v=uint16_t(B::Stone);
        if(i==3)v=uint16_t(B::Stone);
        if(k%997==0)v=65535;
        words[i*R::words_per_chunk+k/2]|=v<<((k%2)*16);
    }
    assert(p->gpu_base.assign(4,{0,1,2,3},std::move(words),R::Encoding::Packed16));
    for(size_t i=0;i<4;++i){
        Chunk_Block_Grid got;Chunk owner;g.calls=0;
        g.generate_prepared_chunk_impl(p,i,got,&owner);
        assert(got.ids==oracle[i].ids&&owner.counts==owners[i].counts);
        if(i==0)assert(g.calls<40);
        if(i==3)assert(g.calls==0);
        assert(g.floor_calls==0);
    }
    // Exhaustive packed pair cases including all 16-bit IDs, marker and real air.
    std::array<uint32_t,512> packed{};std::array<uint16_t,1024> decoded{};
    for(uint32_t base=0;base<65536;base+=1024){
        for(size_t j=0;j<512;++j)packed[j]=(base+2*j)|((base+2*j+1)<<16u);
        auto r=R::decode_base_layer<1024>(packed.data(),decoded.data());int count=0;
        for(size_t k=0;k<1024;++k){assert(decoded[k]==base+k);count+=decoded[k]!=0&&decoded[k]!=65535;}
        assert(r.non_air==count&&r.has_fallback==(base==64512));
    }
    // Queue admission uses the worker-provided generator and owns immutable input.
    Chunk_Manager m;
    auto batch=[&](){Chunk_Manager::Gpu_Batch b;b.prepared=p;b.builds.resize(2);return b;};
    unsetenv("OPTICRAFT_VULKAN_BASE_WORLDGEN");
    assert(m.try_submit_gpu_column(batch(),g));
    assert(m.m_gpu_pending.front().gpu_base_voxels&&m.m_gpu_pending.front().input->vulkan);
    assert(m.m_gpu_pending.front().input->region.data.size()==Gpu_Base_Region::words(2));
    assert(m.m_gpu_pending.front().input->columns[0].surface_height==123.5);
    setenv("OPTICRAFT_VULKAN_BASE_WORLDGEN","0",1);
    assert(m.try_submit_gpu_column(batch(),g));
    assert(!m.m_gpu_pending.back().gpu_base_voxels&&m.m_gpu_pending.back().input->region.data.empty());
    auto denied=batch();int before=g.extracted;
    assert(!m.try_submit_gpu_column(std::move(denied),g)&&denied.builds.size()==2&&g.extracted==before);
    m.m_gpu_pending.clear();m.m_gpu_inflight=0;m.m_vulkan_primary_worker=false;
    assert(m.try_submit_gpu_column(batch(),g));assert(!m.m_gpu_pending.back().input->vulkan&&!m.m_gpu_pending.back().gpu_base_voxels);
    m.m_gpu_pending.clear();m.m_gpu_inflight=0;
    auto stale=batch();stale.generation_id=123;
    assert(!m.try_submit_gpu_column(std::move(stale),g)&&stale.builds.size()==2);
    m.m_stop_workers=true;auto stopped=batch();
    assert(!m.try_submit_gpu_column(std::move(stopped),g)&&stopped.builds.size()==2);
    std::cout<<"Production build: 131072 voxel comparisons, 128 layer counts, sky/fallback/mantle; 65536 packed IDs; worker queue admission PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    f = Path(d) / 'handoff.cpp'
    f.write_text(pre + packet_types + post + impl + submit + main)
    exe = Path(d) / 'handoff'
    subprocess.run(['g++','-std=c++20','-Wall','-Wextra','-Werror','-fsanitize=undefined','-I',str(root/'src'),str(f),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
pump = extract(manager, 'void Chunk_Manager::pump_gpu_worldgen()', '\nvoid Chunk_Manager::disk_reader_loop()')
assert 'extract_gpu_material_columns' not in pump and 'extract_gpu_base_region' not in pump
assert 'batch.input->vulkan == m_vulkan_primary' in pump
assert 'batch.input.reset()' in pump and 'publish_gpu_batch(std::move(batch))' in pump
assert 'batch.input = std::move(input)' in submit
assert 'try_submit_gpu_column(std::move(gpu_batch), *generator)' in manager
print('Render-thread handoff source contracts PASS')
