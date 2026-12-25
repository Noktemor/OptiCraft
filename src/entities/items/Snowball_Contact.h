#pragma once
#include <glm/glm.hpp>
#include <cmath>
namespace Snowball_Contact {
inline constexpr float thermal_damage=3.f;
inline constexpr float ordinary_speed=2.f;
inline glm::vec3 impulse(glm::vec3 direction,float speed=ordinary_speed)noexcept{
    direction.y=0.f;
    const float len2=glm::dot(direction,direction);
    if(!std::isfinite(len2)||len2<1e-6f)return {};
    return direction*(speed/std::sqrt(len2));
}
}
