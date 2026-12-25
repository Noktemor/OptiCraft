#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace Fishing_Item_Hook {
struct Contact {std::uint64_t id;glm::vec3 center;float time;bool living=false;};

// The cap excludes any part of the flight beyond the last traversable sample.
inline std::optional<float> entry(glm::vec3 start,glm::vec3 displacement,glm::vec3 low,glm::vec3 high,float cap=1.f) {
    float first=0.f,last=cap;
    for(int axis=0;axis!=3;++axis){
        if(std::abs(displacement[axis])<1e-7f){
            if(start[axis]<low[axis]||start[axis]>high[axis])return {};
        }else{
            const float a=(low[axis]-start[axis])/displacement[axis];
            const float b=(high[axis]-start[axis])/displacement[axis];
            first=std::max(first,std::min(a,b));
            last=std::min(last,std::max(a,b));
            if(first>last)return {};
        }
    }
    return first;
}

inline glm::vec3 reel_velocity(glm::vec3 drop,glm::vec3 toward) {
    auto d=toward-drop;
    d.y=0.f;
    const float length=glm::length(d);
    if(length>.001f)d*=std::min(10.f,length*2.2f)/length;
    d.y=std::clamp(2.f+(toward.y-drop.y)*.75f,1.f,5.f);
    return d;
}
}
