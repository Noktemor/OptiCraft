#pragma once
#include <cmath>
#include <glm/glm.hpp>

namespace Pig_Ride {
struct Input {
    bool mounted=false;
    bool guided=false;
    glm::vec3 look{0.f};
};
inline constexpr float seat_height=1.08f;
inline constexpr float drive_speed=3.f;
inline constexpr float max_step=.20f;
inline constexpr glm::vec3 seat_at(glm::vec3 feet) noexcept {
    return feet+glm::vec3(0.f,seat_height,0.f);
}
inline glm::vec3 guidance(const Input& input) noexcept {
    if(!input.mounted||!input.guided||!std::isfinite(input.look.x)||!std::isfinite(input.look.z))
        return glm::vec3(0.f);
    const auto horizontal=glm::vec2(input.look.x,input.look.z);
    const float l2=glm::dot(horizontal,horizontal);
    if(!std::isfinite(l2)||l2<.0001f)return glm::vec3(0.f);
    const auto heading=horizontal*(drive_speed/std::sqrt(l2));
    return glm::vec3(heading.x,0.f,heading.y);
}
}
