#pragma once
#include <glm/glm.hpp>
#include <cmath>
namespace Skeleton_Fear {
inline constexpr float radius=6.f,vertical=3.f,escape_distance=5.f;
inline bool near(glm::vec3 skeleton,glm::vec3 wolf) noexcept {
    const auto d=skeleton-wolf;
    return std::abs(d.y)<=vertical&&glm::dot(d,d)<radius*radius;
}
inline glm::vec3 escape(glm::vec3 skeleton,glm::vec3 wolf) noexcept{
    auto away=skeleton-wolf;away.y=0;
    const float length=glm::length(away);
    return length>.001f?away/length:glm::vec3(1,0,0);
}
}
