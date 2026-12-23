#pragma once

#include "world/enchanting/Depth_Grip.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

namespace Depth_Hum {
inline constexpr float seconds=26.f;
inline constexpr unsigned interval_ticks=640; // 32 seconds at the fixed 20 Hz combat clock
inline constexpr float reach=10.f,vertical_reach=4.5f;
inline constexpr float mining_speed=.5f;
inline constexpr unsigned recovery_ticks=interval_ticks-static_cast<unsigned>(seconds*20.f);
static_assert(recovery_ticks>=100u);

inline unsigned saved_cooldown(float remaining) noexcept {
    if(!std::isfinite(remaining)||remaining<=0.f)return recovery_ticks;
    return static_cast<unsigned>(std::ceil(std::min(remaining,seconds)*20.f))+recovery_ticks;
}

constexpr float work_seconds(float dt,bool wet_without_grip,bool affected) noexcept {
    return Depth_Grip::work_seconds(dt,wet_without_grip)*(affected?mining_speed:1.f);
}
constexpr bool in_reach(glm::vec3 source,glm::vec3 eye) noexcept {
    const float x=eye.x-source.x,y=eye.y-source.y,z=eye.z-source.z;
    return x*x+z*z<=reach*reach&&y>=-vertical_reach&&y<=vertical_reach;
}
constexpr bool may_pulse(bool post_guard,bool survival,bool active,unsigned delay) noexcept {
    return post_guard&&survival&&!active&&!delay;
}
}
