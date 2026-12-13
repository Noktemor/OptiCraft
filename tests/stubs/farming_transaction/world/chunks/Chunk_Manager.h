#pragma once
#include "world/blocks/Block_Types.h"
#include "math/Hash_Utils.h"
#include <unordered_map>
#include <vector>
#include <glm/glm.hpp>
struct Chunk_Manager {
    std::unordered_map<glm::ivec3,Block_Types,Chunk_Key_Hash> blocks;
    std::unordered_map<glm::ivec3,uint8_t,Chunk_Key_Hash> meta;
    bool loaded=true,reject=false; mutable unsigned unloaded_reads=0;
    glm::ivec3 get_chunk_coords_for_world(int x,int y,int z) const {return {x/32,y/32,z/32};}
    bool is_chunk_loaded(int,int,int)const{return loaded;}
    const void* get_chunk(int,int,int)const{return loaded?this:nullptr;}
    size_t get_loaded_count() const{return loaded?1:0;}
    template<class Fn>void for_each_loaded_chunk_position(Fn&& f)const{if(loaded)f(glm::ivec3(0));}
    Block_Types get_block_world(int x,int y,int z) const {if(!loaded)++unloaded_reads;auto it=blocks.find({x,y,z});return it==blocks.end()?Block_Types::Air:it->second;}
    uint8_t get_block_meta_world(int x,int y,int z)const{if(!loaded)++unloaded_reads;auto it=meta.find({x,y,z});return it==meta.end()?0:it->second;}
    uint8_t get_packed_light_world(int,int,int)const{return 15;}
    bool set_plant_block_world(glm::ivec3 p,Block_Types b,uint8_t m){if(reject||!loaded)return false;blocks.at(p)=b;meta.at(p)=m;return true;}
    bool set_block_world(int x,int y,int z,Block_Types b){if(reject||!loaded)return false;blocks.at({x,y,z})=b;return true;}
    bool set_structure_blocks_world(const std::vector<std::pair<glm::ivec3,Block_Types>>& w,std::vector<glm::ivec3>& changed){if(reject||!loaded)return false;changed.reserve(changed.size()+w.size());for(auto [p,b]:w){blocks.at(p)=b;changed.push_back(p);}return true;}
};
