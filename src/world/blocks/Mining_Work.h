#pragma once
#include "world/structures/Depth_Hum.h"
namespace Mining_Work {
inline constexpr float unsupported_speed=.2f;
constexpr float haste_mining(int level)noexcept{return level<0?1.f:1.f+.2f*float(level+1);}
constexpr float haste_attack(int level)noexcept{return level<0?1.f:1.f+.1f*float(level+1);}
constexpr float seconds(float dt,bool wet_without_grip,bool pressure,bool unsupported) noexcept {
    return Depth_Hum::work_seconds(dt,wet_without_grip,pressure)*(unsupported?unsupported_speed:1.f);
}
}
