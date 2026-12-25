#!/usr/bin/env bash
# Compile the real crop/sapling managers against a minimal resident world adapter.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/world/chunks"
# Use the project's normal GLM headers: current crop code shares worldgen types.
cat > "$tmp/world/chunks/Chunk_Manager.h" <<'CPP'
#pragma once
#include "world/blocks/Block_Types.h"
#include "math/Hash_Utils.h"
#include "world/chunks/Chunk.h"
#include <unordered_set>
#include <unordered_map>
#include <vector>
class World_Generator;
// Discovery is outside these transaction fixtures; no speculative chunk.
struct Test_Chunk {const Chunk_Block_Grid& get_blocks()const{static Chunk_Block_Grid g;return g;}};
class Chunk_Manager {
public:
    const Test_Chunk* get_chunk(int,int,int)const{return nullptr;}
    const World_Generator* world_generator()const{return nullptr;}
    bool precipitation_open_column(glm::ivec3)const{return false;}
    bool light_stable_for_simulation()const{return true;}
    bool place_player_block_world(glm::ivec3 p,Block_Types t,uint8_t m){return set_plant_block_world(p,t,m);}

    std::unordered_set<glm::ivec3,Chunk_Key_Hash> loaded;
    std::unordered_map<glm::ivec3,Block_Types,Chunk_Key_Hash> blocks;
    std::unordered_map<glm::ivec3,uint8_t,Chunk_Key_Hash> meta;
    mutable size_t probes=0, visits=0, unloaded_reads=0;
    bool reject_edit=false;
    static int div(int v,int n){return v/n-(v%n<0);}
    glm::ivec3 get_chunk_coords_for_world(int x,int y,int z) const{return {div(x,Config::chunk_size),div(y,Config::chunk_height),div(z,Config::chunk_size)};}
    bool is_chunk_loaded(int x,int y,int z)const{++probes;return loaded.contains({x,y,z});}
    size_t get_loaded_count()const{return loaded.size();}
    template<class F>void for_each_loaded_chunk_position(F&& f)const{for(auto c:loaded){++visits;f(c);}}
    Block_Types get_block_world(int x,int y,int z)const{if(!loaded.contains(get_chunk_coords_for_world(x,y,z))){++unloaded_reads;return Block_Types::Air;}auto i=blocks.find({x,y,z});return i==blocks.end()?Block_Types::Air:i->second;}
    uint8_t get_packed_light_world(int,int,int)const{return 0xf0;}
    uint8_t get_block_meta_world(int x,int y,int z)const{auto i=meta.find({x,y,z});return i==meta.end()?0:i->second;}
    bool set_block_meta_world(int x,int y,int z,uint8_t v){if(reject_edit)return false;meta[{x,y,z}]=v;return true;}
    bool set_plant_block_world(glm::ivec3 p,Block_Types t,uint8_t v=0){
        if(reject_edit || !loaded.contains(get_chunk_coords_for_world(p.x,p.y,p.z)))return false;
        auto next=blocks;auto next_meta=meta;
        next[p]=t;next_meta[p]=v;blocks.swap(next);meta.swap(next_meta);return true;
    }
    bool set_block_world(int x,int y,int z,Block_Types t){if(reject_edit||!loaded.contains(get_chunk_coords_for_world(x,y,z)))return false;blocks[{x,y,z}]=t;return true;}
    bool set_structure_blocks_world(const std::vector<std::pair<glm::ivec3,Block_Types>>& writes,std::vector<glm::ivec3>& changed){
        if(reject_edit)return false;
        for(auto [p,b]:writes)if(!loaded.contains(get_chunk_coords_for_world(p.x,p.y,p.z)))return false;
        // Model the real setter's all-or-nothing grid contract under allocation faults.
        auto next=blocks;auto out=changed;
        for(auto [p,b]:writes){next[p]=b;out.push_back(p);}
        blocks.swap(next);changed.swap(out);return true;
    }
    void set_blocks_world_batch(const std::vector<std::pair<glm::ivec3,Block_Types>>& writes,std::vector<glm::ivec3>& changed){for(auto [p,b]:writes)if(set_block_world(p.x,p.y,p.z,b))changed.push_back(p);}
};
CPP
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG -ffunction-sections -fdata-sections ${CXXFLAGS:-} -I"$tmp" -I"$root/src" -I"$root/external/opensimplex" -I"$root/external/glad/include" -I"$root/external/stb" -I"$root/external/cgltf" "${PLANT_TEST_SOURCE:-$here/tests/resident_plants.cpp}" "$root/src/world/crafting/Crop_Manager.cpp" "$root/src/world/crafting/Sapling_Manager.cpp" -Wl,--gc-sections -o "$tmp/test"
"$tmp/test"
