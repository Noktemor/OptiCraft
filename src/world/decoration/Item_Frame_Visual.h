#pragma once
#include <optional>
#include "world/blocks/Block_Types.h"

struct Item_Frame_Visual {
    glm::vec3 center{},normal{0,0,1};
    Block_Types item=Block_Types::Air;
    uint8_t angle=0;
    float light=0.f;
    uint8_t art=0;
    std::optional<glm::vec4> item_uv; // Visual-only, never part of the saved frame.
    std::optional<uint8_t> map_slot;
    uint32_t pigment=0;
};
