#pragma once
#include "world/chunks/Chunk.h"
#include <unordered_map>
struct StubChunkPosition {int32_t x=0,y=0,z=0;};
struct Renderable_Chunk { StubChunkPosition position{}; };
class Chunk_Manager {
public:
    uint64_t epoch=1;
    mutable uint64_t reads=0;
    std::unordered_map<OptiCraft::Vulkan::ChunkKey,Chunk,OptiCraft::Vulkan::ChunkKeyHash> chunks;
    const Chunk* get_chunk(int x,int y,int z)const {
        ++reads;
        auto it=chunks.find({0,x,y,z});return it==chunks.end()?nullptr:&it->second;
    }
    uint64_t vulkan_resident_epoch()const{return epoch;}
};
