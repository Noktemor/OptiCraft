#pragma once
#include <map>
#include <vector>
#include <set>
#include <tuple>
#include <cassert>
#include <glm/glm.hpp>
#include "world/blocks/Block_Types.h"
class Chunk_Manager {
    using Key=std::tuple<int,int,int>;
    static int div(int n) {return n>=0?n/32:(n-31)/32;}
public:
    std::map<Key,Block_Types> blocks;
    std::map<Key,uint8_t> light;
    std::map<Key,uint8_t> metadata;
    std::set<Key> missing;
    bool failWrite=false;
    mutable unsigned reads=0;
    glm::ivec3 get_chunk_coords_for_world(int x,int y,int z) const {return {div(x),div(y),div(z)};}
    bool is_chunk_loaded(int x,int y,int z) const {return !missing.contains({x,y,z});}
    Block_Types get_block_world(int x,int y,int z) const {
        auto c=get_chunk_coords_for_world(x,y,z);assert(is_chunk_loaded(c.x,c.y,c.z)); ++reads;
        auto it=blocks.find({x,y,z}); return it==blocks.end()?Block_Types::Air:it->second;
    }
    void set_blocks_world_batch(const std::vector<std::pair<glm::ivec3,Block_Types>>& writes,std::vector<glm::ivec3>& out){for(const auto& [p,t]:writes)if(set_block_world(p.x,p.y,p.z,t))out.push_back(p);}
    uint8_t get_packed_light_world(int x,int y,int z) const { auto it=light.find({x,y,z}); return it==light.end()?uint8_t(0xf0):it->second; }
    uint8_t get_block_meta_world(int x,int y,int z) const { auto it=metadata.find({x,y,z}); return it==metadata.end()?uint8_t(0):it->second; }
    bool set_block_meta_world(int x,int y,int z,uint8_t meta) {if(failWrite)return false;metadata[{x,y,z}]=meta;return true;}
    bool set_block_world(int x,int y,int z,Block_Types t) {if(failWrite)return false;blocks[{x,y,z}]=t;return true;}
};
