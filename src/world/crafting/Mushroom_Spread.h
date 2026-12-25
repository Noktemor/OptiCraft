#pragma once
#include "world/crafting/Mushroom_Blocks.h"
#include "world/crafting/Soil_Blocks.h"
#include "world/chunks/Chunk_Manager.h"
namespace Mushroom_Spread {
using B=Block_Types;
inline constexpr int density_limit=5;
inline std::optional<B> read(const Chunk_Manager& w,glm::ivec3 p){
    if(p.y<Config::world_min_y||p.y>Config::world_max_y)return {};
    const auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);
    if(!w.is_chunk_loaded(c.x,c.y,c.z))return {};
    return w.get_block_world(p.x,p.y,p.z);
}
inline bool habitat(const Chunk_Manager& w,glm::ivec3 p){
    const auto below=read(w,p-glm::ivec3(0,1,0));
    if(!below)return false;
    if(*below==Mushroom_Growth::mycelium||*below==Soil_Blocks::podzol)return true;
    const auto& support=get_block_props(*below);
    if(!support.is_solid||!support.is_opaque||support.shape!=Block_Shape::None)return false;
    const auto light=w.get_packed_light_world(p.x,p.y,p.z);
    return w.light_stable_for_simulation()&&std::max(unsigned(light>>4),unsigned(light&15u))<=12u;
}
inline bool plant(Chunk_Manager& w,glm::ivec3 target,B kind){
    return Mushroom_Growth::small(kind)&&read(w,target)==B::Air&&habitat(w,target)&&
        w.set_plant_block_world(target,kind,0);
}
inline bool spread(Chunk_Manager& w,glm::ivec3 source,glm::ivec3 target){
    const auto d=target-source;
    if(d==glm::ivec3(0)||std::abs(d.x)>2||std::abs(d.z)>2||std::abs(d.y)>1)return false;
    const auto kind=read(w,source);
    if(!kind||!Mushroom_Growth::small(*kind)||read(w,target)!=B::Air||
       !habitat(w,source)||!habitat(w,target))return false;
    int count=0;
    for(int y=-1;y<=1;++y)for(int z=-4;z<=4;++z)for(int x=-4;x<=4;++x){
        const auto cell=read(w,target+glm::ivec3(x,y,z));
        if(!cell)return false; // density across an unknown boundary is not proof
        if(*cell==*kind&&++count>=density_limit)return false;
    }
    return w.set_plant_block_world(target,*kind,0);
}
}
