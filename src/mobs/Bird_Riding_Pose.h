#pragma once

#include <array>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtx/quaternion.hpp>

namespace Bird_Riding_Pose {
inline constexpr float scale=.55f;
inline constexpr float seat_lift=.14f;
inline constexpr float seat_back=.15f;
inline constexpr std::array<const char*,2> joints{"Left_Leg","Right_Leg"};

inline glm::vec3 anchor(glm::vec3 chicken,float yaw_degrees) noexcept {
    if(!std::isfinite(yaw_degrees))return chicken;
    const float yaw=glm::radians(yaw_degrees);
    return chicken+glm::vec3(-seat_back*std::sin(yaw),seat_lift,-seat_back*std::cos(yaw));
}

inline const std::array<glm::quat,2>& limb_rotations() noexcept {
    static const auto splay=[] {
        constexpr glm::vec3 down(0.f,-1.f,0.f);
        return std::array<glm::quat,2>{
            glm::rotation(down,glm::normalize(glm::vec3(-.72f,-.60f,.15f))),
            glm::rotation(down,glm::normalize(glm::vec3(.72f,-.60f,.15f)))};
    }();
    return splay;
}
} // namespace Bird_Riding_Pose
