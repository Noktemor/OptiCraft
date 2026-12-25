#pragma once
#include "world/crafting/Soil_Blocks.h"
#include "world/chunks/Chunk_Manager.h"
namespace Coarse_Dirt {
inline bool till(Chunk_Manager& w,glm::ivec3 p){
    const auto above=p+glm::ivec3(0,1,0);
    if(p.y<Config::world_min_y||above.y>Config::world_max_y)return false;
    const auto a=w.get_chunk_coords_for_world(p.x,p.y,p.z),b=w.get_chunk_coords_for_world(above.x,above.y,above.z);
    return w.is_chunk_loaded(a.x,a.y,a.z)&&w.is_chunk_loaded(b.x,b.y,b.z)&&
        w.get_block_world(p.x,p.y,p.z)==Soil_Blocks::coarse_dirt&&
        w.get_block_world(above.x,above.y,above.z)==Block_Types::Air&&
        w.set_plant_block_world(p,Block_Types::Dirt,0);
}
}
