#!/usr/bin/env python3
"""Production one-level preparation and region packing with deterministic terrain
and decoration stubs. Real ordered-overlay collector and packet compiler.
No actual noise generation, full generator build, or Vulkan execution implied.
"""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[2]
src=(root/'src/world/generation/World_Generator.cpp').read_text()
def cut(a,b):
    i=src.index(a);return src[i:src.index(b,i)]
actual=cut('bool World_Generator::owned_gpu_identity_current','bool World_Generator::extract_gpu_material_columns')+cut('bool World_Generator::extract_gpu_base_region','bool World_Generator::export_gpu_noise_tables')
pre=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <memory>
#include <iostream>
#include "world/generation/Gpu_Owned_Worldgen_Input.h"
#include "world/generation/Gpu_Material_Result.h"
#include "world/generation/Generation_Overlay.h"
constexpr int kSeaLevel=63;
enum class Terrain_Mode {Noise,Flat,Void,Nether,End};
enum class Biome_Id {Plains,Forest,Count};
enum class Cave_Kind {None,Air,Water,Sealed_Dry,Sealed_Flooded};
struct Dimension {Terrain_Mode terrain=Terrain_Mode::Noise;bool ground=true,caves=true,rivers=true,villages=true,sky_islands=true;};
struct River_Network {struct Column {bool river=false;int top=0,water=0,bed=0;};};
struct Chunk_Block_Grid {
    void unpack(Block_ID* ptr) const { for(size_t i=0;i<32768;++i)ptr[i]=Block_ID(1u+(i%7u)); }
};
class World_Generator {
public:
    struct Column {double surface_height=64.25;int height=64;Biome_Id biome=Biome_Id::Plains;};
    struct Prepared_Column {
        static constexpr size_t Layer=1024,Voxels=32768;
        int chunk_x=0,chunk_z=0;std::vector<int> chunk_ys;
        bool need_ground_columns=true,need_caves=true;Terrain_Mode terrain=Terrain_Mode::Noise;
        std::array<Column,1024> columns{};
        std::array<River_Network::Column,1024> river_columns{};
        std::vector<Cave_Kind> cave_flat;
    };
    Dimension dimension;Dimension* m_dimension=&dimension;
    int dummy=1;const int* m_noise_environment=&dummy;
    struct {const int* gradients;} m_caves{&dummy};
    const int *m_cave_network=&dummy,*m_river_network=&dummy,*m_structures=&dummy;
    uint32_t m_cache_epoch=123,m_seed=17,dim=4;Biome_Id biome=Biome_Id::Forest;std::string folder="classic";
    mutable int preparations=0,decorations=0,villages=0;
    bool distinct_caves=false,malformed=false,invalid_height=false,invalid_biome=false,oversized=false,empty=false;
    uint32_t get_dimension_id()const{return dim;} Biome_Id get_biome()const{return biome;}
    const std::string& get_generation_folder()const{return folder;}
    std::shared_ptr<Prepared_Column> prepare_chunk_column(int x,int z,const std::vector<int>& ys)const{
        ++preparations;assert(!ys.empty()&&ys.size()<=9);auto p=std::make_shared<Prepared_Column>();
        p->chunk_x=x;p->chunk_z=z;p->chunk_ys=ys;p->need_caves=dimension.caves;
        for(size_t i=0;i<1024;++i){p->columns[i]={double(i)+64.25,int(i)+64,Biome_Id(i%2)};}
        if(invalid_height)p->columns[0].surface_height=NAN;
        if(invalid_biome)p->columns[0].biome=Biome_Id::Count;
        if(p->need_caves){p->cave_flat.resize(malformed?1:32768*ys.size());for(size_t i=0;i<p->cave_flat.size();++i)p->cave_flat[i]=Cave_Kind((i%32768 + (distinct_caves?(ys[i/32768]+1000)%5:0))%5);}
        p->river_columns[3]={true,69,63,59};return p;
    }
    bool export_gpu_cave_packet(int x,int z,Gpu_Cave_Dispatch::Packet& out)const{return Gpu_Cave_Dispatch::make(x,z,63,out.push);}
    Block_Types surface_block_for(int,int,const Column&)const{return Block_Types::Sand;}
    Block_Types subsurface_block_for(int,int,int,const Column&)const{return Block_Types::Stone;}
    bool may_decorate_chunk(int,int,int)const{return !empty;}
    void decorate_column(Generation_Overlay& o,int x,int z)const{
        ++decorations;
        if(x==o.get_chunk_x()*32-Config::decoration_overhang && z==o.get_chunk_z()*32-Config::decoration_overhang){
            o.set_block(0,0,0,Block_Types::Sand);o.set_meta(0,0,0,9);
            o.set_block(-1,0,0,Block_Types::Stone); // clipped
        }
    }
    void place_villages_in_chunk(Generation_Overlay& o)const{
        ++villages;if(empty)return;
        o.set_block(0,0,0,Block_Types::Stone);o.set_meta(0,0,0,3);
        if(oversized)for(size_t i=0;i<8193;++i)o.set_meta(0,0,0,2);
    }
    void generate_prepared_chunk(const std::shared_ptr<Prepared_Column>&,size_t,Chunk_Block_Grid&)const{}
    bool prepare_owned_gpu_input(int,int,int,Gpu_Owned_Worldgen_Input&,bool=false)const;
    bool prepare_owned_gpu_column(int,int,const std::vector<int>&,std::vector<Gpu_Owned_Worldgen_Input>&,bool=false)const;
    bool owned_gpu_identity_current(const Gpu_Owned_Worldgen_Identity&)const;
    bool extract_gpu_base_region(const std::shared_ptr<Prepared_Column>&,const std::vector<size_t>&,std::array<Gpu_Material_Column,1024>&,Gpu_Base_Region&)const;
};
'''
post=r'''
int main(){
    World_Generator g,other;Gpu_Owned_Worldgen_Input input;
    assert(!g.owned_gpu_identity_current(input.identity()));
    for(int y:{Config::world_min_chunk_y,0,2,6,Config::world_max_chunk_y}){
        assert(g.prepare_owned_gpu_input(-7,y,4,input));
        assert(input.x()==-7&&input.y()==y&&input.z()==4&&g.owned_gpu_identity_current(input.identity()));
        assert(!other.owned_gpu_identity_current(input.identity()));
        assert(input.region().data.size()==Gpu_Base_Region::words(1));
        for(size_t i=0;i<1024;++i){auto& c=input.columns()[i];assert(c.surface_height==double(i)+64.25&&c.biome==i%2&&c.padding==3);}
        auto& r=input.region().data;assert(r[2+3*4]==59&&r[3+3*4]==63&&r[4+3*4]==69);
        assert(r[5+3*4]==(uint32_t(Block_Types::Sand)|(uint32_t(Block_Types::Stone)<<16)));
        for(size_t i=0;i<32768;++i){unsigned kind=i%5;unsigned want=kind==0?0:kind==1||kind==3?1:2;
            assert(((r[Gpu_Base_Region::cave_offset+i/16]>>((i%16)*2))&3)==want);}
        const auto& w=input.overlay();assert(w.base.empty()&&w.level==0&&w.valid_certified_snapshot_input());
        assert(w.packet.tasks.size()==1&&w.packet.commands.size()==2); // Stage133 compact final snapshot
        uint32_t a=0,b=0,m=0;auto edits=Generation_Overlay_Packet::apply(w.packet.commands,a,b,m);
        assert(edits==2&&uint16_t(a)==uint16_t(Block_Types::Stone)&&m==3);
    }
    assert(g.preparations==5&&g.villages==5&&g.decorations==5*48*48);
    Gpu_Owned_Worldgen_Input fp32;
    assert(g.prepare_owned_gpu_input(-7,0,4,fp32,true));
    assert(fp32.fp32Oracle().size()==16384u);
    assert(fp32.fp32Oracle()[0]==(1u|(2u<<16u)));
    assert(input.fp32Oracle().empty());
    g.distinct_caves=true;
    std::vector<Gpu_Owned_Worldgen_Input> batch;
    const std::vector<int> ys{6,-1,2,0};
    const auto before=g.preparations;
    assert(g.prepare_owned_gpu_column(-7,4,ys,batch)&&g.preparations==before+1&&batch.size()==ys.size());
    assert(batch[0].cave()&&batch[0].cave()==batch[1].cave()&&batch[0].cave()->valid_for(-7,4));
    for(size_t i=0;i<ys.size();++i){Gpu_Owned_Worldgen_Input single;
        assert(g.prepare_owned_gpu_input(-7,ys[i],4,single));
        assert(batch[i].y()==ys[i]&&batch[i].region().data==single.region().data);
        assert(batch[i].overlay().packet.commands==single.overlay().packet.commands);
        for(size_t c=0;c<1024;++c)assert(batch[i].columns()[c].surface_height==single.columns()[c].surface_height&&batch[i].columns()[c].padding==single.columns()[c].padding);
    }
    for(const auto& bad:std::vector<std::vector<int>>{{},{1,1},{Config::world_max_chunk_y+1},std::vector<int>(10,0)})assert(!g.prepare_owned_gpu_column(0,0,bad,batch)&&batch.size()==ys.size());
    g.malformed=true;assert(!g.prepare_owned_gpu_column(0,0,ys,batch)&&batch[0].y()==6);g.malformed=false;
    g.oversized=true;assert(!g.prepare_owned_gpu_column(0,0,ys,batch)&&batch[0].y()==6);g.oversized=false;
    g.distinct_caves=false;
    std::cout<<"Stage80: shared region, per-level cave slices and ordered overlay equivalence PASS\n";

    const auto expect=input.region().data;
    auto fail=[&]{assert(!g.prepare_owned_gpu_input(1,2,3,input));assert(input.x()==-7&&input.region().data==expect);};
    g.dimension.terrain=Terrain_Mode::Flat;fail();g.dimension.terrain=Terrain_Mode::Noise;
    g.dimension.ground=false;fail();g.dimension.ground=true;
    g.m_noise_environment=nullptr;fail();g.m_noise_environment=&g.dummy;
    g.m_caves.gradients=nullptr;fail();g.m_caves.gradients=&g.dummy;
    g.m_cave_network=nullptr;fail();g.m_cave_network=&g.dummy;
    g.m_river_network=nullptr;fail();g.m_river_network=&g.dummy;
    g.m_structures=nullptr;fail();g.m_structures=&g.dummy;
    g.malformed=true;fail();g.malformed=false;
    g.invalid_height=true;fail();g.invalid_height=false;
    g.invalid_biome=true;fail();g.invalid_biome=false;
    g.oversized=true;fail();g.oversized=false;
    for(int v:{INT32_MIN,INT32_MAX}){assert(!g.prepare_owned_gpu_input(v,0,0,input));assert(!g.prepare_owned_gpu_input(0,0,v,input));}
    assert(!g.prepare_owned_gpu_input(0,Config::world_max_chunk_y+1,0,input));
    assert(!g.prepare_owned_gpu_input(0,Config::world_min_chunk_y-1,0,input));
    ++g.m_cache_epoch;assert(!g.owned_gpu_identity_current(input.identity()));--g.m_cache_epoch;
    ++g.m_seed;assert(!g.owned_gpu_identity_current(input.identity()));--g.m_seed;
    ++g.dim;assert(!g.owned_gpu_identity_current(input.identity()));--g.dim;
    g.biome=Biome_Id::Plains;assert(!g.owned_gpu_identity_current(input.identity()));g.biome=Biome_Id::Forest;
    g.folder="other";assert(!g.owned_gpu_identity_current(input.identity()));g.folder="classic";
    g.empty=true;g.dimension.rivers=false;g.dimension.caves=false;g.dimension.sky_islands=false;
    assert(g.prepare_owned_gpu_input(0,3,0,input));assert(input.overlay().packet.commands.empty());
    assert(!input.cave());
    assert(input.columns()[0].padding==1&&input.region().data[2+3*4]==2147483647u);
    for(size_t i=Gpu_Base_Region::cave_offset;i<input.region().data.size();++i)assert(input.region().data[i]==0);
    std::cout<<"Stage68: five levels, 5120 column fields, 163840 cave classifications, ordered flora/village, empty work, invalid inputs and world identity PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d);q=p/'world/blocks/Block_Types.h';q.parent.mkdir(parents=True);q.write_text('#pragma once\n#include <cstdint>\nusing Block_ID=uint16_t;enum class Block_Types:Block_ID {Air,Water,Stone,Sand,Mantle_Stone,Count};\nnamespace Block_Meta { constexpr uint8_t direction_mask=3; }\n')
    (p/'test.cpp').write_text(pre+actual+post)
    subprocess.run(['g++','-std=c++20','-O2','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(p),'-I',str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
