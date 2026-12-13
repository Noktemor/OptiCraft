#pragma once
#include "world/blocks/Torch_Mount.h"
#include "world/blocks/Block_Types.h"

namespace Torch_Flame {
inline constexpr bool active(Block_Types t) {
    return t==Block_Types::Torch||t==Block_Types::Signal_Clamp;
}
struct Emitter {
    glm::ivec3 cell{};
    uint8_t meta=0;
    bool copper=false;
    glm::vec3 tip() const { return glm::vec3(cell)+Torch_Mount::tip(meta,copper); }
};
}
