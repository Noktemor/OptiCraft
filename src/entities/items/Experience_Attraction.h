#pragma once
#include <glm/glm.hpp>
#include <cmath>

namespace Experience_Attraction {
// Physical velocity target, never a teleport or an inventory transfer.
// At the boundary the force falls to zero; accelerate smoothly near the player.
inline constexpr float radius=8.f;
inline bool pull(glm::vec3 center,glm::vec3 target,float dt,glm::vec3& velocity){
    if(!(dt>0.f)||!std::isfinite(dt))return false;
    const auto delta=target-center;
    const float d2=glm::dot(delta,delta);
    if(!(d2>1.e-6f&&d2<radius*radius))return false;
    const float distance=std::sqrt(d2);
    const float closeness=1.f-distance/radius;
    const float speed=8.f*std::sqrt(closeness);
    const auto desired=delta*(speed/distance);
    const float blend=1.f-std::exp(-10.f*dt);
    velocity+=(desired-velocity)*blend;
    return true;
}
}
