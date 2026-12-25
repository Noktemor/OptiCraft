#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <cmath>
#include <optional>
namespace Cat_Perch {
inline constexpr float radius=3.5f,owner_radius=8.f,probe_interval=2.f,dwell=8.f,cooldown=12.f,hop_reach=1.25f;
inline constexpr bool chest(Block_Types b){return b==Block_Types::Chest||b==Block_Types::Signal_Chest;}
inline glm::vec3 feet(glm::ivec3 p){return glm::vec3(p)+glm::vec3(.5f,1.f,.5f);}
inline bool on_top(glm::vec3 p,glm::ivec3 cell){
    const auto d=p-feet(cell);
    return std::abs(d.y)<.10f&&std::abs(d.x)<.45f&&std::abs(d.z)<.45f;
}
template<class Valid>
std::optional<glm::ivec3> find(glm::vec3 pos,Valid&& valid){
    const auto base=glm::ivec3(glm::floor(pos));float best=radius*radius;std::optional<glm::ivec3> result;
    for(int y=-2;y<=0;++y)for(int z=-4;z<=4;++z)for(int x=-4;x<=4;++x){
        const auto p=base+glm::ivec3(x,y,z);const auto d=feet(p)-pos;
        const float dist=glm::dot(d,d);
        // Only a reachable one-block step, same-level or existing perch.
        if(std::abs(d.y)>1.01f||dist>best||!valid(p))continue;
        if(!result||dist<best){result=p;best=dist;}
    }
    return result;
}
}
