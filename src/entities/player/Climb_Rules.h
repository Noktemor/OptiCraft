#pragma once
#include "world/blocks/Ladder_Mount.h"
#include <glm/vec3.hpp>
#include <glm/geometric.hpp>
#include <algorithm>
namespace Climb_Rules {
inline constexpr float climb_speed=3.9f,descent_limit=3.f,horizontal_limit=3.f;
struct Contact {bool attached=false,ladder=false;uint8_t facing=0;};
inline constexpr bool vine(Block_Types b) noexcept{
    return b==Block_Types::Cave_Vine||b==Block_Types::Sky_Vine;
}
// Open trapdoor geometry rotates the northern panel in the opposite
// direction to Ladder_Mount's wall-facing metadata. Use its actual side.
inline constexpr uint8_t trapdoor_wall(uint8_t meta) noexcept{return uint8_t((4u-(meta&3u))&3u);}
template<class Read,class Meta>
std::optional<uint8_t> trapdoor_extension(Block_Types type,glm::ivec3 p,uint8_t meta,Read&& read,Meta&& get_meta){
    if(get_block_props(type).shape!=Block_Shape::Trapdoor||!(meta&4u))return {};
    const auto below=p-glm::ivec3(0,1,0);
    const auto support=read(below);
    if(!support||*support==Wall_Vine::block||!Ladder_Mount::ladder(*support))return {};
    const uint8_t facing=get_meta(below)&3u;
    if(facing!=trapdoor_wall(meta)||Ladder_Mount::state(below,facing,read,*support)!=Ladder_Mount::State::Supported)return {};
    return facing;
}
inline glm::vec3 wall(uint8_t facing) noexcept{
    return glm::vec3(Ladder_Mount::offset(facing));
}
inline float vertical(Contact c,float velocity,glm::vec3 wish,bool jump,bool crouch) noexcept{
    if(!c.attached)return velocity;
    const bool upward=jump||(c.ladder?glm::dot(wish,wall(c.facing))>.01f:
                                          glm::dot(wish,wish)>.0001f);
    if(crouch&&!jump)return 0.f;
    if(upward)return climb_speed;
    return std::clamp(velocity,-descent_limit,climb_speed);
}
}
