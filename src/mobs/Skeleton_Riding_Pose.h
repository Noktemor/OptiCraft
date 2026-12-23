#pragma once

#include <array>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtx/quaternion.hpp>

namespace Skeleton_Riding_Pose {
inline constexpr float seat_lift=.15f;
inline constexpr float seat_back=.47f;
inline constexpr std::array<const char*,4> joints{"Thigh_L","Shin_L","Thigh_R","Shin_R"};

inline glm::vec3 anchor(glm::vec3 spider, float yaw_degrees) noexcept {
    if(!std::isfinite(yaw_degrees))return spider;
    const float yaw=glm::radians(yaw_degrees);
    return spider+glm::vec3(-seat_back*std::sin(yaw),seat_lift,-seat_back*std::cos(yaw));
}

inline const std::array<glm::quat,4>& limb_rotations() noexcept {
    static const auto rotations=[] {
        constexpr glm::vec3 down(0.f,-1.f,0.f);
        const auto thigh=[](float side) {return glm::normalize(glm::vec3(side*.90f,-.12f,.42f));};
        const auto calf=[](float side) {return glm::normalize(glm::vec3(side*.21f,-.94f,-.26f));};
        const auto left=glm::rotation(down,thigh(1.f)),right=glm::rotation(down,thigh(-1.f));
        return std::array<glm::quat,4>{left,glm::inverse(left)*glm::rotation(down,calf(1.f)),
                                      right,glm::inverse(right)*glm::rotation(down,calf(-1.f))};
    }();
    return rotations;
}
} // namespace Skeleton_Riding_Pose
