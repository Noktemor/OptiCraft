#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <cmath>
#include <optional>

namespace Marsh_Hut {
inline constexpr glm::ivec3 home_offset{24,9,24};
inline constexpr int discover_radius = 36;
inline constexpr float sleep_radius = 43.f;
inline constexpr float avoid_on_admission = 6.f;

inline glm::vec3 feet(glm::ivec3 home) noexcept {
    return glm::vec3(home)+glm::vec3(.5f,0.f,.5f);
}
inline float horizontal_squared(glm::vec3 from,glm::vec3 to) noexcept {
    const auto d=to-from;
    return d.x*d.x+d.z*d.z;
}
// Village-side observers may stay below the porch during daylight. At night
// the resident watches the lower stairs too; it still needs the stock LOS.
inline bool watches(glm::ivec3 home,glm::vec3 p,bool night) noexcept {
    const auto d=p-feet(home);
    return std::abs(d.x)<=5.25f&&d.z>=-4.75f&&d.z<=(night?7.75f:5.75f)&&
           d.y>=(night?-3.25f:-1.75f)&&d.y<=2.5f;
}

// Keep all original stair treads/routes. Two little lamp brackets distinguish
// a homestead from the old empty hut, without obstructing the central steps.
inline constexpr Block_Types lamp=Block_Types::Mine_Lantern;
inline constexpr glm::ivec3 lamps[]={{22,9,29},{26,9,29}};

template<class Sample> bool original_access(glm::ivec3 h,Sample&& sample) {
    using B=Block_Types;
    const auto at=[&](int x,int y,int z){return sample(h+glm::ivec3(x,y,z));};
    if(at(0,-1,0)!=B::Mangrove_Planks||at(0,0,0)!=B::Air||at(0,1,0)!=B::Air)return false;
    // One stocked entrance lane, usable both ways. A missing chunk is not air.
    for(int dx:{0,-1,1}){
        bool lane=true;
        for(int z=0;z<=7&&lane;++z){
            const int y=z<5?0:4-z;
            lane=at(dx,y-1,z)==B::Mangrove_Planks&&
                 at(dx,y,z)==B::Air&&at(dx,y+1,z)==B::Air;
        }
        if(!lane)continue;
        // Bottom stair at y=-3, natural approach may differ by one walking
        // jump only; no liquid, blocked approach or missing data.
        for(int y=-3;y>=-4;--y){
            const auto floor=at(dx,y-1,8),a=at(dx,y,8),b=at(dx,y+1,8);
            if(floor&&a==B::Air&&b==B::Air&&get_block_props(*floor).is_solid&&
               get_block_props(*floor).shape==Block_Shape::None)return true;
        }
    }
    return false;
}
}
