#pragma once
#include "world/crafting/Mushroom_Spread.h"
namespace Soil_Cover {
using B=Block_Types;
inline constexpr bool surface(B b)noexcept{
    return b==B::Grass||b==Mushroom_Growth::mycelium;
}
inline constexpr int light(uint8_t packed)noexcept{
    return std::max(int(packed>>4),int(packed&15));
}
inline bool step(Chunk_Manager& w,glm::ivec3 p,glm::ivec3 target){
    // Exact resident cells only. Global light work can invalidate a cached sample,
    // so neither growth nor death is committed until its waves are resolved.
    if(!w.light_stable_for_simulation())return false;
    const auto b=Mushroom_Spread::read(w,p);
    if(!b||!surface(*b))return false;
    const glm::ivec3 up{0,1,0};
    const auto above=Mushroom_Spread::read(w,p+up);
    if(!above)return false;
    const auto& ceiling=get_block_props(*above);
    const int source=light(w.get_packed_light_world(p.x,p.y+1,p.z));
    if((ceiling.is_opaque||ceiling.state==Block_State::Liquid)&&source<4)return w.set_plant_block_world(p,B::Dirt,0);
    if(source<9||ceiling.is_opaque||ceiling.state==Block_State::Liquid)return false;
    const auto d=target-p;
    if(d==glm::ivec3(0)||std::abs(d.x)>1||std::abs(d.z)>1||d.y< -3||d.y>1)return false;
    if(Mushroom_Spread::read(w,target)!=B::Dirt)return false;
    const auto cover=Mushroom_Spread::read(w,target+up);
    if(!cover||get_block_props(*cover).is_opaque||get_block_props(*cover).state==Block_State::Liquid)return false;
    if(light(w.get_packed_light_world(target.x,target.y+1,target.z))<4)return false;
    return w.set_plant_block_world(target,*b,0);
}
}
