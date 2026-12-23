#pragma once
#include "world/blocks/Block_Types.h"
#include <array>
#include <optional>
#include <glm/glm.hpp>

namespace Sporeback_Forage {
inline constexpr std::array<glm::ivec2,13> offsets{{
    {0,0},{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1},
    {2,0},{-2,0},{0,2},{0,-2}
}};
// Never query or mutate generator-only blocks. Up to 39 resident probes.
template<class Read> std::optional<glm::vec3> target(glm::vec3 at,glm::vec3 home,Read&& read){
    const glm::ivec3 base(glm::floor(at));
    std::optional<glm::vec3> found;
    float best=8.f;
    for(auto off:offsets)for(int dy:{0,1,-1}){
        const auto cell=base+glm::ivec3(off.x,dy,off.y);
        const auto point=glm::vec3(cell)+glm::vec3(.5f,0.f,.5f);
        auto roam=point-home;roam.y=0.f;
        if(glm::dot(roam,roam)>121.f)continue;
        const auto d=point-at;const auto dist=glm::dot(d,d);
        if(dist>=best)continue;
        const auto block=read(cell);
        if(block && *block==Block_Types::Mushroom){best=dist;found=point;}
    }
    return found;
}
}
