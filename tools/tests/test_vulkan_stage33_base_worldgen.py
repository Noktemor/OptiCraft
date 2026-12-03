#!/usr/bin/env python3
"""Compile production region packing + adoption bodies with a stub terrain/noise oracle.
This tests host logic under UBSan, not a Vulkan driver or a full World_Generator build.
For adapted compute execution: GPU_WORLDGEN_VULKAN_BASE=1 test_gpu_worldgen_parity.py.
"""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[2]
src=(root/'src/world/generation/World_Generator.cpp').read_text()
def extract(start,end):
    a=src.index(start);return src[a:src.index(end,a)]
actual=extract('bool World_Generator::extract_gpu_base_region(', '\nbool World_Generator::export_gpu_noise_tables')+extract('bool World_Generator::adopt_gpu_base(', '\nconst uint32_t* World_Generator::resolved_gpu_base')+extract('Block_Types World_Generator::block_in_column(const Column& column,\n                                             int world_x, int world_y,\n                                             int world_z,', '\n// This is the exact X/Z projection')
pre=r'''
#include "world/generation/Gpu_Worldgen_Data.h"
#include "world/generation/Gpu_Material_Result.h"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <memory>
#include <cmath>
namespace Config {constexpr int chunk_size=32,chunk_height=32,world_min_y=-256,world_max_y=1024;}
constexpr int kSeaLevel=63;
using Block_ID=uint16_t;
enum class Terrain_Mode { Noise, Flat };
enum class Block_Types:Block_ID {Air,Water,Stone,Deep_Stone,Rare_Mineral,Diamond_Ore,Gold_Ore,Copper_Ore,Lapis_Ore,Coal_Ore,Iron_Ore,Mossy_Stone,Sand,Gravel,Red_Sand,Mud,Snow_Block,Ice,Grass,Slime_Block,Cloud_Stone,Dirt,Mantle_Stone,Count};
enum class Cave_Kind : uint8_t {None,Air,Water,Sealed_Dry,Sealed_Flooded};
enum class River_Kind {None,Air,Water};
struct Cave_Network {Cave_Kind kind_at(int,int,int) const {return Cave_Kind::None;}};
struct River_Network {struct Column {bool river=false;int top=0,water=0,bed=0;}; River_Kind kind_at(int,int,int) const {return River_Kind::None;}};
struct Column {double surface_height=55.5;int height=55;};
struct Dimension {bool ground=true,rivers=true,caves=true,sky_islands=true;};
using Subsurface_Coordinates=int;
class World_Generator {
public:
    struct Prepared_Column {
        static constexpr size_t Voxels=32768,Layer=1024;
        Terrain_Mode terrain=Terrain_Mode::Noise;
        bool need_ground_columns=true,need_caves=true;
        int chunk_x=-7,chunk_z=4;
        std::vector<int> chunk_ys{1,6,-2,-9,-8};
        std::array<Column,1024> columns{};
        std::array<int,1024> solid_top{},subsurface_coordinates{};
        std::array<River_Network::Column,1024> river_columns{};
        std::vector<Cave_Kind> cave_flat=std::vector<Cave_Kind>(5*Voxels,Cave_Kind::None);
        Gpu_Material_Result gpu_base;
    };
    Dimension dimension{}; Dimension* m_dimension=&dimension;
    River_Network* m_river_network=nullptr; Cave_Network* m_cave_network=nullptr;
    Block_Types surface_block_for(int,int,const Column&) const {return Block_Types::Sand;}
    Block_Types subsurface_block_for(int,int y,int,const Column& c,const int* =nullptr,double=0) const {return c.surface_height-y<=4 ? Block_Types::Dirt:Block_Types::Stone;}
    Block_Types block_in_column(const Column&,int,int,int,const River_Network::Column*,const Cave_Kind*,const int* =nullptr,double=0,Block_Types=Block_Types::Air) const;
    bool extract_gpu_base_region(const std::shared_ptr<Prepared_Column>&,const std::vector<size_t>&,std::array<Gpu_Material_Column,1024>&,Gpu_Base_Region&) const;
    bool adopt_gpu_base(const std::shared_ptr<Prepared_Column>&,const std::vector<size_t>&,std::vector<uint32_t>&&) const;
};
'''
post=r'''
int main(){
    using R=Gpu_Base_Region;using M=Gpu_Material_Result;using B=Block_Types;
    World_Generator g;
    auto p=std::make_shared<World_Generator::Prepared_Column>();
    p->solid_top.fill(63);
    for(size_t k=0;k<p->cave_flat.size();++k)p->cave_flat[k]=static_cast<Cave_Kind>(k%5);
    p->river_columns[0]={true,55,52,49};
    std::array<Gpu_Material_Column,1024> cols{};
    R region;
    assert(g.extract_gpu_base_region(p,{2,0},cols,region));
    assert(region.data.size()==R::words(2) && region.data[0]==63 && region.data[1]==(uint32_t(B::Water)|(uint32_t(B::Mantle_Stone)<<16)));
    assert(region.data[2]==49 && region.data[3]==52 && region.data[4]==55);
    assert(region.data[5]==(uint32_t(B::Sand)|(uint32_t(B::Dirt)<<16)));
    assert(region.data[6]==2147483647u && cols[0].padding==3 && cols[1023].padding==3);
    for(size_t j=0;j<2;++j)for(size_t v=0;v<R::voxels;++v){
        auto orig=p->cave_flat[(j==0?2:0)*R::voxels+v];
        uint32_t expected=orig==Cave_Kind::None?0:orig==Cave_Kind::Air||orig==Cave_Kind::Sealed_Dry?1:2;
        assert(((region.data[R::cave_offset+j*R::cave_words+v/16]>>((v%16)*2))&3)==expected);
    }
    assert(!g.extract_gpu_base_region(p,{0,0},cols,region));
    assert(!g.extract_gpu_base_region(p,{5},cols,region));
    auto good=[&](const std::vector<size_t>& ids){
        std::vector<uint32_t> words(ids.size()*M::words_per_chunk,0);
        for(size_t j=0;j<ids.size();++j)for(size_t k=0;k<M::voxels;++k){
            size_t ci=ids[j],c=k%1024;int y=p->chunk_ys[ci]*32+int(k/1024);
            uint32_t id=0;
            if(y>=Config::world_min_y&&y<=Config::world_max_y){
                if(y==-256)id=uint32_t(B::Mantle_Stone);
                else if(y>=200)id=R::fallback;
                else if(y<=p->solid_top[c])id=uint32_t(g.block_in_column(p->columns[c],int(c%32),y,int(c/32),&p->river_columns[c],&p->cave_flat[ci*M::voxels+k]));
            }
            words[j*M::words_per_chunk+k/2]|=id<<((k%2)*16);
        }
        return words;
    };
    assert(g.adopt_gpu_base(p,{2,0},good({2,0})));
    assert(p->gpu_base.has_level(0)&&p->gpu_base.has_level(2)&&!p->gpu_base.has_level(1));
    auto bad=good({2,0});bad[123]=0xfffe0001u;
    assert(!g.adopt_gpu_base(p,{2,0},std::move(bad))); // invalid unsampled ID
    bad=good({2,0});bad[0]=uint32_t(B::Grass); // not necessarily sampled at level 2; level 0 starts at second payload
    bad[M::words_per_chunk]=uint32_t(B::Grass);
    assert(!g.adopt_gpu_base(p,{2,0},std::move(bad))); // allowed but wrong sampled ID
    assert(!g.adopt_gpu_base(p,{2,2},good({2,0})));
    assert(p->gpu_base.has_level(2)); // rejected result leaves previous data intact
    // Air is real data, not skipped by parity. At level 0 cell zero is stone/cave-dependent;
    // find a sampled non-air and flip to real air.
    bad=good({0});bool changed=false;
    for(size_t sample=0;sample<96;++sample){size_t k=sample*4051u%M::voxels;auto shift=(k%2)*16;
        if(((bad[k/2]>>shift)&65535u)!=0){bad[k/2]&=~(65535u<<shift);changed=true;break;}}
    assert(changed&&!g.adopt_gpu_base(p,{0},std::move(bad)));
    assert(g.adopt_gpu_base(p,{1,3},good({1,3})));
    assert(p->gpu_base.at(3,0)==0);
    assert(p->gpu_base.at(1,32767)==R::fallback);
    bad=good({1});size_t k=0;for(size_t sample=0;sample<96;++sample){k=(sample*4051u+7919u)%M::voxels;if(k/1024>=8)break;}
    bad[k/2]&=~(65535u<<((k%2)*16)); // a sky fallback must not be published as air
    assert(!g.adopt_gpu_base(p,{1},std::move(bad)));
    // Repair both halves of a packed word, including actual air; do not consume sky markers.
    auto repaired=good({0,2});auto reference=repaired;
    repaired[17]=0xffffffffu;
    repaired[M::words_per_chunk+19]=(repaired[M::words_per_chunk+19]&0xffff0000u)|R::fallback;
    assert(g.adopt_gpu_base(p,{0,2},std::move(repaired)));
    for(size_t j=0;j<2;++j)for(size_t k=0;k<M::voxels;++k)
        assert(p->gpu_base.at(j==0?0:2,k)==M::unpack(reference.data()+j*M::words_per_chunk,k));
    assert(g.adopt_gpu_base(p,{4},good({4})));
    for(size_t k=0;k<1024;++k)assert(p->gpu_base.at(4,k)==uint32_t(B::Mantle_Stone));
    bad=good({4});bad[13]=0;assert(!g.adopt_gpu_base(p,{4},std::move(bad)));
    bad=good({4});bad[600]=uint32_t(B::Mantle_Stone);assert(!g.adopt_gpu_base(p,{4},std::move(bad)));
    bad=good({1});bad[5000]=0;assert(!g.adopt_gpu_base(p,{1},std::move(bad)));
    bad=good({3});bad[13]=uint32_t(B::Stone);assert(!g.adopt_gpu_base(p,{3},std::move(bad)));
    assert(p->gpu_base.at(4,26)==uint32_t(B::Mantle_Stone)); // failed result did not replace prior result
    g.dimension.rivers=false;g.dimension.sky_islands=false;p->need_caves=false;
    assert(g.extract_gpu_base_region(p,{0},cols,region));
    assert(cols[0].padding==1 && region.data[2]==2147483647u);
    for(size_t i=R::cave_offset;i<region.data.size();++i)assert(region.data[i]==0);
    std::cout<<"Production region packing: 65536 cave codes, profiles, sparse indices, adoption, 65536 repaired-result comparisons, floor and positional validation PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/'base.cpp'; f.write_text(pre+actual+post)
    exe=Path(d)/'base'
    subprocess.run(['g++','-DOPTICRAFT_WORLDGEN_PARITY_AUDIT=1','-std=c++20','-Wall','-Wextra','-Werror','-fsanitize=undefined','-I',str(root/'src'),str(f),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
backend=(root/'src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp').read_text()
manager=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
assert 'Gpu_Base_Region::levels_reserved*sizeof(uint32_t)' in backend
assert 'region.data.size()!=Gpu_Base_Region::words(ys.size())' in backend
assert 'batch.gpu_base_voxels = generator.extract_gpu_base_region' in manager
assert 'm_gpu_active->gpu_base_voxels' in manager and 'generator->adopt_gpu_base' in manager
assert 'gpu_base.level_words(index)' in src and 'row[cidx] != Gpu_Base_Region::fallback' in src
print('Host ABI / CPU worker source contracts PASS')
