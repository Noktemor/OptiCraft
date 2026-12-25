#pragma once
#include "world/blocks/Block_Types.h"

struct Armor_Stand_Visual {
    glm::vec3 base{},forward{0,0,-1};
    float packed_light=0.f;
    std::array<Block_Types,4> gear{};
    std::array<uint32_t,4> pigments{};
};
