#!/usr/bin/env python3
"""Exercise production CPU adoption with a stub material oracle; no Vulkan/GLM required.
Actual adapted Vulkan compute execution is in test_gpu_worldgen_parity.py (PACKED mode).
"""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[2]
source=(root/'src/world/generation/World_Generator.cpp').read_text()
start=source.index('bool World_Generator::adopt_gpu_materials(')
end=source.index('\nbool World_Generator::adopt_gpu_base',start)
actual=source[start:end]
pre=r'''
#include "world/generation/Gpu_Material_Result.h"
#include <cassert>
#include <memory>
#include <iostream>
namespace Config {constexpr int chunk_size=32,chunk_height=32,world_min_y=-256,world_max_y=1024;}
using Block_ID=uint16_t;
enum class Block_Types:Block_ID {Air,Stone,Deep_Stone,Rare_Mineral,Diamond_Ore,Gold_Ore,Copper_Ore,Lapis_Ore,Coal_Ore,Iron_Ore,Mossy_Stone};
struct Column {int height=100;double surface_height=100.5;};
class World_Generator {
public:
    struct Prepared_Column {
        static constexpr size_t Voxels=32768;
        int chunk_x=-7,chunk_z=4;
        std::vector<int> chunk_ys{-4,-3,-2,-1,0,1,2,3,4};
        std::array<Column,1024> columns{};
        std::array<int,1024> subsurface_coordinates{};
        Gpu_Material_Result gpu_materials;
    };
    Block_Types subsurface_block_for(int,int,int,const Column&,const int*,double) const {return Block_Types::Stone;}
    bool adopt_gpu_materials(const std::shared_ptr<Prepared_Column>&,
        const std::vector<size_t>&,std::vector<uint32_t>&&,Gpu_Material_Result::Encoding) const;
};
'''
post=r'''
int main(){
    using R=Gpu_Material_Result;
    World_Generator g;
    auto p=std::make_shared<World_Generator::Prepared_Column>();
    auto good=[] { return std::vector<uint32_t>(2*R::words_per_chunk,0x00010001u); };
    assert(g.adopt_gpu_materials(p,{2,0},good(),R::Encoding::Packed16));
    assert(p->gpu_materials.at(0,0)==1 && p->gpu_materials.at(2,32767)==1);
    assert(!p->gpu_materials.has_level(1));
    auto bad=good();bad[123]=0xfffe0001u; // not a sampled parity location, still reject
    assert(!g.adopt_gpu_materials(p,{2,0},std::move(bad),R::Encoding::Packed16));
    bad=good();bad[(2*7919u%R::voxels)/2]=0x00020002u; // valid ID, wrong sampled value
    assert(!g.adopt_gpu_materials(p,{2,0},std::move(bad),R::Encoding::Packed16));
    assert(!g.adopt_gpu_materials(p,{2,2},good(),R::Encoding::Packed16));
    assert(!g.adopt_gpu_materials(p,{8,0},good(),R::Encoding::Packed16)); // above surface
    assert(p->gpu_materials.at(2,0)==1); // no publication on failure
    std::vector<uint32_t> gl(R::voxels,1);
    gl[7919]=0; // explicit CPU fallback
    assert(g.adopt_gpu_materials(p,{1},std::move(gl),R::Encoding::Legacy32));
    assert(p->gpu_materials.at(1,7919)==0&&p->gpu_materials.at(1,7920)==1);
    assert(!p->gpu_materials.has_level(2));
    std::cout<<"Production adoption: sparse levels, packed/legacy, whitelist, parity and fallback PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/'adopt.cpp';f.write_text(pre+actual+post)
    exe=Path(d)/'adopt'
    subprocess.run(['g++','-DOPTICRAFT_WORLDGEN_PARITY_AUDIT=1','-std=c++20','-Wall','-Wextra','-Werror','-fsanitize=undefined','-I',str(root/'src'),str(f),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
# Check actual host ABI and worker hookup rather than claiming a mock Vulkan driver test.
backend=(root/'src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp').read_text()
manager=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
assert '(9*(voxels/2)+9)*sizeof(uint32_t)' in backend and 'output.resize(count_*(voxels/2))' in backend
assert 'encoding = Gpu_Material_Result::Encoding::Packed16' in manager
assert 'std::move(job.materials), job.encoding' in manager
assert 'gpu_materials.level_words(index)' in source and 'Gpu_Material_Result::unpack(gpu_materials, voxel_index)' in source
print('Host ABI and worker source contracts PASS')
