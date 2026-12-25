#pragma once
#include "entities/hostile/Hostile_Kind.h"
#include <glm/glm.hpp>
#include <cstdint>

namespace Natural_Hostile_Despawn {
inline constexpr float hard_distance=128.f,soft_distance=32.f;
inline constexpr uint16_t idle_limit=600;
inline constexpr unsigned roll_bound=800;
constexpr bool valid_idle(unsigned ticks)noexcept{return ticks<=idle_limit;}
inline bool outside_soft(glm::vec3 mob,glm::vec3 player)noexcept{
    const auto d=mob-player;return d.x*d.x+d.y*d.y+d.z*d.z>soft_distance*soft_distance;
}
// First 600 active steps grant a grace period. After that the independent
// owner draw can retire an ordinary actor; a nearby player clears the timer.
constexpr bool advance_idle(uint16_t& elapsed,bool outside,unsigned roll)noexcept{
    if(!outside){elapsed=0;return false;}
    if(elapsed<idle_limit){++elapsed;return false;}
    return roll==0;
}
constexpr bool ordinary(Hostile_Kind k)noexcept{
    return k==Hostile_Kind::Zombie||skeleton_archer(k)||k==Hostile_Kind::Spider||
        k==Hostile_Kind::Slime||k==Hostile_Kind::Witch||k==Hostile_Kind::DuneWorn||k==Hostile_Kind::MineSpinner;
}
inline bool outside(glm::vec3 mob,glm::vec3 player)noexcept{
    const auto d=mob-player;
    return d.x*d.x+d.y*d.y+d.z*d.z>hard_distance*hard_distance;
}
}
