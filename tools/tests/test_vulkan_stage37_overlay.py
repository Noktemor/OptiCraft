#!/usr/bin/env python3
"""Production overlay, palette and finalization replay vs original per-edit path (stub world)."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
cpp = (root / 'src/world/chunks/Chunk.cpp').read_text()
h = (root / 'src/world/chunks/Chunk.h').read_text()
gen = (root / 'src/world/generation/World_Generator.cpp').read_text()
def cut(s, a, b):
    i = s.index(a)
    return s[i:s.index(b, i)]
# The placement rules must not observe writes made by previous commands.
for body in [cut(gen, 'void World_Generator::place_villages_in_chunk(', 'bool World_Generator::may_decorate_chunk('),
             gen[gen.index('void World_Generator::decorate_column('):]]:
    import re
    assert set(re.findall(r'\bchunk\.(\w+)\(', body)) <= {'get_chunk_x','get_chunk_y','get_chunk_z','set_block','set_meta','capture_structure','capture_tree','capture_tree_candidate','capture_road','village_occupied_at'}
pre = r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include <random>
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Overlay_Work.h"
constexpr size_t k_max_block_types=65536;
enum class Block_Mesh_Type {Solid}; enum class Block_Mesh_Style {Block};
enum class Block_Shape {None}; enum class Block_State {Solid};
struct Block_Properties { bool is_opaque; Block_Mesh_Type mesh_type{}; Block_Mesh_Style mesh_style{}; Block_Shape shape{}; Block_State state{}; };
const Block_Properties& get_block_props(Block_Types t) {static const Block_Properties yes{true}, no{false}; return (static_cast<Block_ID>(t)%3==1)?yes:no;}
bool block_occludes_view(Block_Types t){return get_block_props(t).is_opaque;}
struct Block_Registry {
    std::array<bool,65536> table{};
    Block_Registry(){for(size_t i=0;i<table.size();++i)table[i]=i%3!=1;}
    static Block_Registry& get_instance(){static Block_Registry r;return r;}
    const bool* sky_transparent_table(){return table.data();}
};
'''
stub = r'''
struct World_Generator {
    std::vector<uint32_t> flora, village;
    bool may_decorate_chunk(int,int,int) const{return true;}
    void write(Generation_Overlay& o,const std::vector<uint32_t>& v) const {
        for(uint32_t w:v){int x=(w>>16)&31,z=(w>>21)&31,y=(w>>26)&31;
            if(w>>31)o.set_meta(x,y,z,uint8_t(w));else o.set_block(x,y,z,Block_Types(w&65535));}
    }
    void decorate_column(Generation_Overlay& o,int x,int z) const {
        if(x==o.get_chunk_x()*32 && z==o.get_chunk_z()*32)write(o,flora);
    }
    void place_villages_in_chunk(Generation_Overlay& o) const{write(o,village);}
};
struct Chunk {
    Chunk_Block_Grid m_blocks;
    std::array<int,32> m_layer_block_count{};
    std::array<int8_t,1024> m_column_top_opaque{};
    int m_chunk_x=-3,m_chunk_y=2,m_chunk_z=-7;
    World_Generator* m_world_generator=nullptr;
    uint64_t m_blocks_version=1; bool m_is_modified=false; unsigned dirty=0;
    void mark_mesh_dirty(){++dirty;} void mark_section_mesh_dirty(int){++dirty;}
    void recalculate_metadata(); void recalculate_column_heightmap();
    void finish_generation(bool,bool); void adopt_generation_overlay(const std::vector<uint32_t>&,uint64_t); void set_meta(int,int,int,uint8_t); bool set_block(int,int,int,Block_Types);
};
'''
main = r'''
int main(){
    std::mt19937 rng(1327);
    unsigned compared=0;
    for(int scene=0;scene<16;++scene){
        World_Generator g; Chunk actual,ref; actual.m_world_generator=&g;
        std::array<Block_ID,32768> base{};
        for(auto& v:base)v=scene%4==0?0:scene%4==1?1:Block_ID(rng()%16);
        actual.m_blocks.assign_flat(base.data()); ref.m_blocks.assign_flat(base.data());
        actual.recalculate_metadata(); ref.recalculate_metadata();
        for(int i=0;i<100;++i){int x=rng()%32,y=rng()%32,z=rng()%32;uint8_t m=uint8_t(rng());
            actual.m_blocks.set_meta(x,y,z,m); ref.m_blocks.set_meta(x,y,z,m);}
        std::vector<uint32_t> storage; Generation_Overlay o(-3,2,-7,storage);
        assert(o.get_chunk_x()==-3&&o.get_chunk_z()==-7&&o.get_chunk_y()==2);
        o.set_block(-1,0,0,Block_Types(1)); o.set_meta(32,0,0,1); assert(storage.empty());
        for(int i=0;i<(scene%2 ? 64 : 4000);++i){int x=rng()%32,y=rng()%32,z=rng()%32;
            if(i%4==0)o.set_meta(x,y,z,uint8_t(rng()));else o.set_block(x,y,z,Block_Types(rng()%65536));}
        o.set_block(31,31,31,Block_Types(65535)); assert(storage.back()==0x7fffffffu);
        o.set_meta(31,31,31,255); assert(storage.back()==0xffff00ffu);
        o.set_block(31,31,31,Block_Types(65535)); // same ID must retain metadata
        g.flora=storage;
        Generation_Overlay v(-3,2,-7,storage); assert(storage.empty());
        for(int i=0;i<(scene%2 ? 32 : 1000);++i){int x=rng()%32,y=rng()%32,z=rng()%32;v.set_block(x,y,z,Block_Types(rng()%5));}
        v.set_block(0,0,0,Block_Types(5)); v.set_meta(0,0,0,91);
        v.set_block(0,0,0,Block_Types(5)); v.set_block(0,0,1,Block_Types(4));
        v.set_meta(0,0,1,100); v.set_block(0,0,1,Block_Types::Air);
        v.set_meta(31,31,31,0); // explicit zero is significant
        g.village=storage;
        for(auto* stream:{&g.flora,&g.village}){
            for(uint32_t w:*stream){int x=(w>>16)&31,z=(w>>21)&31,y=(w>>26)&31;
                if(w>>31)ref.set_meta(x,y,z,uint8_t(w));else ref.set_block(x,y,z,Block_Types(w&65535));}
        }
        ref.m_blocks.compact(); ref.recalculate_metadata();
        actual.finish_generation(false,scene%4<2);
        assert(actual.m_layer_block_count==ref.m_layer_block_count);
        assert(actual.m_column_top_opaque==ref.m_column_top_opaque);
        assert(actual.m_blocks_version==ref.m_blocks_version);
        assert(actual.dirty==1&&!actual.m_is_modified);
        for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            assert(actual.m_blocks.get(x,y,z)==ref.m_blocks.get(x,y,z));
            assert(actual.m_blocks.get_meta(x,y,z)==ref.m_blocks.get_meta(x,y,z)); ++compared;}
        assert(actual.m_blocks.get_meta(0,0,0)==91&&actual.m_blocks.get_meta(0,0,1)==0);
    }
    // Stage39: verified packed output is adopted directly, without replaying decorations.
    for(int scene=0;scene<8;++scene){
        World_Generator g; Chunk ref,actual; ref.m_world_generator=&g; actual.m_world_generator=&g;
        std::array<Block_ID,32768> ids{};
        std::vector<uint32_t> base(16384),ops;
        for(size_t i=0;i<ids.size();++i){ids[i]=Block_ID(rng()%37);base[i/2]|=uint32_t(ids[i])<<((i&1)*16);}
        Generation_Overlay o(-3,2,-7,ops);
        for(int i=0;i<5000;++i){int x=rng()%32,y=rng()%32,z=rng()%32;
            if(i%3)o.set_block(x,y,z,Block_Types(rng()%128));else o.set_meta(x,y,z,uint8_t(rng()));}
        g.flora=ops;ref.m_blocks.assign_flat(ids.data());ref.recalculate_metadata();ref.finish_generation(false,true);
        Gpu_Overlay_Work w;assert(w.prepare(2,base,ops));
        auto output=base;output.resize(16384+8192+w.packet.tasks.size());
        size_t t=0;for(auto task:w.packet.tasks){output[16384+8192+t++]=Generation_Overlay_Packet::apply(
            std::span<const uint32_t>(w.packet.commands).subspan(task.begin,task.end-task.begin),
            output[2*task.group],output[2*task.group+1],output[16384+task.group]);}
        uint64_t edits=0;assert(w.verify(output,edits));
        for(size_t pos:{size_t(0),size_t(16384),output.size()-1}){output[pos]^=1;assert(!w.verify(output,edits));output[pos]^=1;}
        assert(!w.verify(std::span<const uint32_t>(output).first(output.size()-1),edits));
        assert(w.verify(output,edits));actual.adopt_generation_overlay(output,edits);
        assert(actual.m_layer_block_count==ref.m_layer_block_count&&actual.m_column_top_opaque==ref.m_column_top_opaque);
        assert(actual.m_blocks_version==ref.m_blocks_version&&actual.dirty==ref.dirty&&!actual.m_is_modified);
        for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            assert(actual.m_blocks.get(x,y,z)==ref.m_blocks.get(x,y,z));
            assert(actual.m_blocks.get_meta(x,y,z)==ref.m_blocks.get_meta(x,y,z));}
        base[0]=0xffffu;Gpu_Overlay_Work rejected;assert(!rejected.prepare(0,base,ops));
    }
    std::cout<<"Stage39 packed adoption: 262144 block/meta comparisons, parity corruption/size/fallback rejection PASS\n";
    // Dense but entirely redundant writes must not dirty or advance a revision.
    {
        World_Generator g; Chunk actual; actual.m_world_generator=&g;
        actual.m_blocks.fill(Block_Types(7)); actual.recalculate_metadata();
        actual.m_blocks.set_meta(0,0,0,92);
        std::vector<uint32_t> storage; Generation_Overlay o(-3,2,-7,storage);
        for(int i=0;i<5000;++i)o.set_block(0,0,0,Block_Types(7));
        g.flora=storage;
        actual.finish_generation(false,true);
        assert(actual.m_blocks_version==1 && actual.dirty==0 && actual.m_blocks.get_meta(0,0,0)==92);
        assert(actual.m_layer_block_count[0]==1024);
        // Cancellation still counts intermediate changes and dirties exactly once.
        Generation_Overlay cancel(-3,2,-7,storage);
        for(int i=0;i<2500;++i){cancel.set_block(0,0,0,Block_Types(8));cancel.set_block(0,0,0,Block_Types(7));}
        g.flora=storage; actual.finish_generation(false,true);
        assert(actual.m_blocks_version==5001 && actual.dirty==1 && actual.m_blocks.get_meta(0,0,0)==0);
    }
    std::cout<<"Stage37 overlay: "<<compared<<" block/meta comparisons, 512 layer counts, 16384 heightmap entries PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    fake = tmp / 'world/blocks/Block_Types.h'; fake.parent.mkdir(parents=True)
    fake.write_text('#pragma once\n#include <cstdint>\nusing Block_ID=uint16_t; namespace Block_Meta { constexpr uint8_t direction_mask=3; } enum class Block_Types:Block_ID { Air=0, Stone=5 };\n')
    code = (pre + cut(h, 'class Chunk_Block_Grid {', '// Each voxel stores') + stub
            + cut(cpp, 'void Chunk_Block_Grid::apply_bits(', 'Chunk::Chunk(')
            + cut(cpp, 'void Chunk::recalculate_metadata()', 'void Chunk::generate_blocks()')
            + cut(cpp, 'void Chunk::finish_generation(', 'std::unique_ptr<Chunk> Chunk::from_resident_words(')
            + cut(cpp, 'void Chunk::set_meta(', 'uint8_t Chunk::get_light(') + main)
    (tmp/'test.cpp').write_text(code)
    subprocess.run(['g++','-DOPTICRAFT_WORLDGEN_PARITY_AUDIT=1','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(tmp),'-I',str(root/'src'),str(tmp/'test.cpp'),'-o',str(tmp/'test')],check=True)
    subprocess.run([str(tmp/'test')],check=True)
