#pragma once
#include "utils/configs/Config_Items.h"
#include "world/decoration/Item_Frames.h"

namespace Wall_Map_Drop {
struct Release {glm::vec3 position,velocity;};

inline std::optional<Release> in_front(const Item_Frames::Frame& f,
                                       std::optional<Block_Types> front) noexcept {
    if(front!=Block_Types::Air||f.side>=Item_Frames::normals.size())return {};
    constexpr float half=Config::dropped_item_size*.5f;
    const glm::vec3 normal(Item_Frames::normals[f.side]);
    // Item coordinates are at its feet. Put its entire collision box in the
    // existing, loaded air cell, outside the support and below any overhang.
    const glm::vec3 at=f.center()+normal*(half+.02f)-glm::vec3(0,half,0);
    const glm::vec3 lo(f.cell());
    if(glm::any(glm::lessThan(at-glm::vec3(half,0,half),lo))||
       glm::any(glm::greaterThanEqual(at+glm::vec3(half,2.f*half,half),lo+glm::vec3(1))))
        return {};
    return Release{at,normal*.55f+glm::vec3(0,.75f,0)};
}
}
