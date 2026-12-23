#pragma once
#include <glm/common.hpp>
#include <glm/vec3.hpp>
#include <cmath>
#include <span>

namespace Bed_Threat {
inline constexpr float horizontal_radius=8.f;
inline constexpr float vertical_radius=5.f;

inline bool within(glm::vec3 head,glm::vec3 feet) noexcept {
    const glm::vec3 delta=feet-head;
    return std::abs(delta.x)<=horizontal_radius&&std::abs(delta.z)<=horizontal_radius&&
           std::abs(delta.y)<=vertical_radius;
}

// Positions come from the simulation's living hostile snapshot, not saved
// rows. The callback answers only residency, never occlusion or pathfinding.
template<class Resident> bool nearby(glm::vec3 head,std::span<const glm::vec3> hostiles,Resident&& resident) {
    for(const auto& feet:hostiles)
        if(within(head,feet)&&resident(glm::ivec3(glm::floor(feet))))return true;
    return false;
}
}
