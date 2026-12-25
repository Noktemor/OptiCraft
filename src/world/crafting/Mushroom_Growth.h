#pragma once
#include "world/chunks/Chunk_Manager.h"
#include "world/crafting/Mushroom_Shape.h"
#include "world/crafting/Soil_Blocks.h"
namespace Mushroom_Growth {
template<class Blocked> bool grow(Chunk_Manager& w,glm::ivec3 root,Blocked&& blocked){
    const auto read=[&](glm::ivec3 p)->std::optional<B>{
        if(p.y<Config::world_min_y||p.y>Config::world_max_y)return {};
        const auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);
        if(!w.is_chunk_loaded(c.x,c.y,c.z))return {};
        return w.get_block_world(p.x,p.y,p.z);
    };
    const auto species=read(root),floor=read(root-glm::ivec3(0,1,0));
    if(!species||!small(*species)||!floor||(*floor!=mycelium&&*floor!=B::Dirt&&*floor!=B::Grass&&*floor!=Soil_Blocks::coarse_dirt&&*floor!=Soil_Blocks::podzol))return false;
    const auto packed=w.get_packed_light_world(root.x,root.y,root.z);
    if(*floor!=mycelium&&*floor!=Soil_Blocks::podzol&&(!w.light_stable_for_simulation()||std::max(unsigned(packed>>4),unsigned(packed&15))>12u))return false;
    try{
        const auto plan=shape(root,*species);
        for(const auto& [p,b]:plan){
            const auto old=read(p);
            if(!old||blocked(p)||(p==root?*old!=*species:*old!=B::Air))return false;
        }
        std::vector<glm::ivec3> changed;
        return !plan.empty()&&w.set_structure_blocks_world(plan,changed);
    }catch(const std::bad_alloc&){return false;}
}
}
