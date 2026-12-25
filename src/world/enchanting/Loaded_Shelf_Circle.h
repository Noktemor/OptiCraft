#pragma once
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Bookshelf.h"
#include "world/enchanting/Shelf_Circle.h"
#include "utils/configs/Config_World.h"
#include <limits>
namespace Loaded_Shelf_Circle {
inline Shelf_Circle::Snapshot scan(const Chunk_Manager& chunks,const glm::ivec3& anchor){
    return Shelf_Circle::scan([&](int dx,int dy,int dz){
        using C=Shelf_Circle::Cell;
        const auto x=int64_t(anchor.x)+dx,y=int64_t(anchor.y)+dy,z=int64_t(anchor.z)+dz;
        if (x<std::numeric_limits<int>::min()||x>std::numeric_limits<int>::max()||
            z<std::numeric_limits<int>::min()||z>std::numeric_limits<int>::max()||
            y<Config::world_min_y||y>Config::world_max_y) return C::Unavailable;
        const auto c=chunks.get_chunk_coords_for_world(int(x),int(y),int(z));
        if(!chunks.is_chunk_loaded(c.x,c.y,c.z))return C::Unavailable;
        const auto type=chunks.get_loaded_block_world(int(x),int(y),int(z));
        if(type==Block_Types::Air)return C::Air;
        return Bookshelf::empowers(type)?C::Shelf:C::Obstruction;
    });
}
}
