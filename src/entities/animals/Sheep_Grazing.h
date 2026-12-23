#pragma once

#include "world/blocks/Block_Types.h"
#include <glm/vec3.hpp>
#include <optional>

namespace Sheep_Grazing {
inline constexpr float duration=1.15f;
inline constexpr float bite_remaining=.45f;
inline constexpr float retry_seconds=1.f;
struct Plan {
    glm::ivec3 cell;
    Block_Types from,to;
    bool operator==(const Plan&) const=default;
};
// Both cells must be resident. Do not eat crops or replace their support,
// and prefer grass plants before the turf below them.
template<class Get>
std::optional<Plan> plan(glm::ivec3 feet,Get&& read) {
    using B=Block_Types;
    const auto below=feet-glm::ivec3(0,1,0);
    const auto ground=read(below),plant=read(feet);
    if(!ground||!plant)return {};
    if(*plant==B::Tall_Grass)return Plan{feet,B::Tall_Grass,B::Air};
    if(*plant==B::Air&&*ground==B::Grass)return Plan{below,B::Grass,B::Dirt};
    return {};
}
}
