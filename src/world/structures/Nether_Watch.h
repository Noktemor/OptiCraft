#pragma once

#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>

namespace Nether_Watch {
struct Post {glm::ivec3 offset; bool ranged;};
// Occupy existing floors without adding phantom markers or changing layouts.
inline constexpr std::array<Post,2> citadel{{{{16,1,0},false},{{-7,2,-6},true}}};
inline constexpr std::array<Post,2> bastion{{{{-13,1,1},false},{{13,6,10},true}}};
inline constexpr float pursuit=18.f;
inline constexpr unsigned restock_ticks=900;
inline bool in_bounds(glm::vec3 home,glm::vec3 p,float r=pursuit){
    const auto d=p-home;
    return d.x*d.x+d.z*d.z<=r*r&&std::abs(d.y)<=6.f;
}
inline glm::vec3 feet(glm::ivec3 p) {return glm::vec3(p)+glm::vec3(.5f,.02f,.5f);}
inline Block_Types floor(bool basalt) {return basalt?Block_Types::Scoria:Block_Types::Blackglass;}
template<class Roll> int embers(Roll&& roll,int looting){
    return 1+(roll(1,100)<=25+15*std::clamp(looting,0,3)?1:0);
}
}
