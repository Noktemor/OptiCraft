#pragma once
#include <glm/glm.hpp>
#include <cmath>
namespace Bird_Shoulder {
inline constexpr float contact=.60f,approach_radius=4.f,cooldown=1.5f;
inline glm::vec3 flat_forward(glm::vec3 f) noexcept {
    f.y=0;const float n=glm::dot(f,f);return n>1.e-8f?f/std::sqrt(n):glm::vec3(0,0,-1);
}
inline glm::vec3 anchor(glm::vec3 feet,glm::vec3 forward,float height,unsigned slot) noexcept {
    const auto f=flat_forward(forward);const glm::vec3 right(-f.z,0,f.x);
    return feet+right*(slot==0?-.52f:.52f)-f*.08f+glm::vec3(0,height-.40f,0);
}
inline float yaw(glm::vec3 forward) noexcept {
    const auto f=flat_forward(forward);return std::atan2(f.x,f.z)*57.295779513f;
}
}
