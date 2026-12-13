#pragma once

#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <optional>

namespace Egg_Hatch {
// One in eight eggs hatches; one in 32 of those hatches yields four chicks.
inline constexpr unsigned count(uint32_t roll) noexcept {
    if(roll&7u)return 0;
    return (roll&248u)?1u:4u;
}

// Search only on the impact side of the collision. An airborne chick
// can fall normally, but must never start spawned inside a solid block.
template<class Clear>
std::optional<glm::vec3> spot(glm::vec3 impact,glm::vec3 heading,Clear&& clear){
    const auto retreat=impact-heading*.17f+glm::vec3(0,.02f,0);
    for(auto delta:{glm::vec3(0),glm::vec3(0,.20f,0),glm::vec3(.17f,0,0),
                    glm::vec3(-.17f,0,0),glm::vec3(0,0,.17f),glm::vec3(0,0,-.17f)}){
        const auto foot=retreat+delta;
        if(glm::dot(foot-impact,heading)<=0.f&&clear(foot))return foot;
    }
    return {};
}
}
