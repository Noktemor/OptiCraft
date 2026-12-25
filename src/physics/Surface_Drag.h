#pragma once
#include "entities/effects/Environment_Damage.h"

// A ground-contact multiplier, independent of liquid flow, gravity and
// vertical impulses. Unknown terrain must never cause generation here.
namespace Surface_Drag {
inline constexpr float soul_sand_factor=.4f,slime_factor=.4f;
inline constexpr float factor(std::optional<Block_Types> floor,bool sneaking=false) noexcept{
    if(floor==Block_Types::Soul_Sand)return soul_sand_factor;
    if(floor==Block_Types::Slime_Block&&!sneaking)return slime_factor;
    return 1.f;
}
inline float ground(const Chunk_Manager& world,glm::vec3 feet,bool grounded){
    if(!grounded)return 1.f;
    const auto p=glm::ivec3(glm::floor(feet-glm::vec3(0,.08f,0)));
    return factor(Environment_Damage::resident_block(world,p.x,p.y,p.z));
}
inline float moving(const Chunk_Manager& world,glm::vec3 feet,bool grounded,glm::vec3 horizontal){
    return horizontal.x!=0.f||horizontal.z!=0.f?ground(world,feet,grounded):1.f;
}
}
