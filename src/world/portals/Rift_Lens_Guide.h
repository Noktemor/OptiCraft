#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>

namespace Rift_Lens_Guide {
struct Reading {
    const char* key = "rift.lens.arrival";
    int distance = 0;
    bool nearby = true;
};

// World bearings: north is -Z, east +X. The site points at the accessible
// surface entrance, even when a player is listening from deep underground.
inline Reading read(glm::vec3 player,glm::ivec3 entry) noexcept {
    const double dx=double(entry.x)+.5-double(player.x);
    const double dz=double(entry.z)+.5-double(player.z);
    const double dy=double(entry.y)-double(player.y);
    const double distance=std::hypot(dx,dz);
    if(!std::isfinite(distance)||!std::isfinite(dy))
        return {"rift.lens.no_signal",0,true};
    if(distance<=6.){
        if(dy>5.)return {"rift.lens.above",0,true};
        if(dy<-5.)return {"rift.lens.below",0,true};
        return {};
    }
    constexpr std::array<const char*,8> names{
        "rift.lens.n","rift.lens.ne","rift.lens.e","rift.lens.se",
        "rift.lens.s","rift.lens.sw","rift.lens.w","rift.lens.nw"
    };
    constexpr double eighth_of_circle=.78539816339744830962;
    const int index=(int(std::lround(std::atan2(dx,-dz)/eighth_of_circle))+8)%8;
    return {names[index],int(std::lround(std::min(distance,16000000.))),false};
}
}
