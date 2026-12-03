#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace Copper_Automation {
inline bool actuator(Block_Types t){return t==Block_Types::Copper_Dispenser||t==Block_Types::Copper_Dropper;}
inline glm::ivec3 direction(uint8_t m){switch(m&7u){case 0:return {0,0,-1};case 1:return {1,0,0};case 2:return {0,0,1};case 3:return {-1,0,0};case 4:return {0,1,0};case 5:return {0,-1,0};default:return {0,0,-1};}}
inline constexpr uint8_t latched=8u, inverted=16u;
inline constexpr int delay=4; // four 20 Hz game ticks
inline int daylight(int sky,float sun_darkness,float sun_cos,bool inverse){
    const int base=std::clamp(sky-static_cast<int>(std::lround(sun_darkness)),0,15);
    return inverse?15-base:std::clamp(static_cast<int>(std::lround(base*std::max(0.f,sun_cos))),0,15);
}
}
