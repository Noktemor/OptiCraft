#pragma once
#include "world/logic/Cauldron_Logic.h"
#include "entities/effects/Environment_Damage.h"
#include "world/chunks/Chunk_Manager.h"
#include <cmath>

namespace Cauldron_Quench {
// Same bounds as the rendered water quad and physical bowl, not a full water voxel.
inline constexpr float surface(uint8_t level) noexcept{return float(16+12*level)/64.f;}
inline bool touches(glm::vec3 local,uint8_t level) noexcept{
    return level>Cauldron_Logic::empty&&level<=Cauldron_Logic::water_full&&
        local.x>2.f/16&&local.x<14.f/16&&local.z>2.f/16&&local.z<14.f/16&&
        local.y>=3.f/16-.025f&&local.y+.015f<surface(level);
}
// Strict AABB overlap with the rendered lava volume, not the bowl walls.
inline bool lava_overlap(glm::vec3 lo,glm::vec3 hi,glm::ivec3 cell) noexcept{
    const auto p=glm::vec3(cell);const auto a=p+glm::vec3(2.f/16,3.f/16,2.f/16);
    const auto b=p+glm::vec3(14.f/16,surface(Cauldron_Logic::water_full),14.f/16);
    return lo.x<b.x&&hi.x>a.x&&lo.y<b.y&&hi.y>a.y&&lo.z<b.z&&hi.z>a.z;
}
// Call only for remaining fire, after ordinary water/rain and immunity.
// A successful owner edit spends one level and authorizes clearing the fire.
inline bool consume(Chunk_Manager& world,glm::vec3 feet){
    if(!std::isfinite(feet.x)||!std::isfinite(feet.y)||!std::isfinite(feet.z))return false;
    const auto p=glm::ivec3(glm::floor(feet));
    const auto b=Environment_Damage::resident_block(world,p.x,p.y,p.z);
    if(b!=Cauldron_Logic::block)return false;
    const auto level=world.get_block_meta_world(p.x,p.y,p.z);
    return touches(feet-glm::vec3(p),level)&&world.set_plant_block_world(p,Cauldron_Logic::block,uint8_t(level-1));
}
}
