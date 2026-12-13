#pragma once
#include "world/blocks/Block_Types.h"

struct Item_Frame_Visual {
    glm::vec3 center{},normal{0,0,1};
    Block_Types item=Block_Types::Air;
    uint8_t angle=0;
    float light=0.f;
};
