#pragma once

#include "world/blocks/Block_Types.h"
#include <glm/vec3.hpp>
#include <optional>
#include <algorithm>

namespace Sheep_Grazing {
inline constexpr float duration=1.15f;
inline constexpr float bite_remaining=.45f;
inline constexpr float retry_seconds=1.f;
// Once-per-second opportunities, equivalent to approximately 1/1000
// (adult) and 1/50 (lamb) per game tick without probing blocks every tick.
inline constexpr float adult_opportunity=.019811135f;
inline constexpr float lamb_opportunity=.33239203f;
inline constexpr float lamb_growth_seconds=60.f;
constexpr float growth_after_bite(float remaining) noexcept {
    return std::max(0.f,remaining-lamb_growth_seconds);
}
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
