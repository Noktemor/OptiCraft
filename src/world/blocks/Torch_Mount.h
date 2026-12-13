#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

namespace Torch_Mount {
inline constexpr std::array<glm::ivec3,5> ordinary_support{{
    {0,-1,0},{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}};
// Copper metadata already uses the order of the six Block_Face entries.
inline constexpr std::array<glm::ivec3,6> copper_support{{
    {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
inline int placed(glm::ivec3 relative_support) {
    for(size_t i=0;i<ordinary_support.size();++i)
        if(ordinary_support[i]==relative_support)return int(i);
    return -1;
}
inline glm::ivec3 support(uint8_t meta,bool copper) {
    const auto i=meta&7u;
    if(copper)return i<copper_support.size()?copper_support[i]:copper_support[3];
    return i<ordinary_support.size()?ordinary_support[i]:ordinary_support[0];
}
inline constexpr float cap_low=40.f/64.f,cap_high=52.f/64.f;
inline constexpr float wall_cap_depth=24.f/64.f;
inline glm::vec3 tip(uint8_t meta,bool copper) {
    const auto mount=support(meta,copper);
    if(mount.y!=0)return {.5f,mount.y<0?cap_high:1.f-cap_low,.5f};
    return glm::vec3(.5f,cap_high,.5f)+glm::vec3(mount)*(.5f-wall_cap_depth);
}
}
