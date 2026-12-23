#pragma once

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

// Game balance values in voxel-player velocity units, not a damage or
// terrain model. This side effect never chooses hits or changes block edits.
namespace Player_Blast_Motion {
inline constexpr float max_horizontal=8.f;
inline constexpr float max_ground_lift=4.f;
inline constexpr float max_air_lift=2.5f;
inline constexpr float combined_horizontal_limit=11.5f;

inline bool finite(glm::vec3 v) noexcept {
    return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
}
inline bool finite_position(glm::vec3 v) noexcept {
    constexpr float safe_cell_envelope=8.e6f; // exact-enough voxel coordinates for ray traversal
    return finite(v)&&std::abs(v.x)<=safe_cell_envelope&&std::abs(v.y)<=safe_cell_envelope&&std::abs(v.z)<=safe_cell_envelope;
}
inline bool close_enough(glm::vec3 feet,glm::vec3 center,float reach) noexcept {
    return finite_position(feet)&&finite_position(center)&&reach>0.f&&reach<=16.f&&
           glm::dot(feet-center,feet-center)<reach*reach;
}
constexpr float ward_fraction(int strongest) noexcept {
    return float(100-15*std::clamp(strongest,0,4))*.01f;
}
inline glm::vec3 launch(glm::vec3 feet,glm::vec3 center,float reach,unsigned clear_rays,
                        int strongest,bool grounded) noexcept {
    if(!clear_rays||!close_enough(feet,center,reach))return {};
    const auto d=feet-center;
    const float fraction=(1.f-glm::length(d)/reach)*.5f*float(std::min(clear_rays,2u))*ward_fraction(strongest);
    const float flat=glm::length(glm::vec2(d.x,d.z));
    const float speed=flat>.0001f ? fraction*max_horizontal/flat : 0.f;
    return {d.x*speed,fraction*(grounded?max_ground_lift:max_air_lift),d.z*speed};
}
inline glm::vec2 merge(glm::vec2 prior,glm::vec2 next) noexcept {
    glm::vec2 combined=prior+next;
    const float magnitude=glm::length(combined);
    if(!std::isfinite(magnitude))return prior;
    if(magnitude>max_horizontal)combined*=max_horizontal/magnitude;
    return combined;
}
inline glm::vec2 movement(glm::vec2 existing,glm::vec2 blast) noexcept {
    // Tool impulse, user movement, and current retain their original values.
    // Only limit the EXTRA travel so ordinary fixed-step collision can stop it.
    const float free=std::max(0.f,combined_horizontal_limit-glm::length(existing));
    const float requested=glm::length(blast);
    if(!std::isfinite(requested)||requested<=0.f||!std::isfinite(free)||free<=0.f)return {};
    return blast*(std::min(requested,free)/requested);
}
inline float lift(float prior,float addition) noexcept {
    if(!std::isfinite(prior)||!std::isfinite(addition)||addition<=0.f)return 0.f;
    return std::min({addition,max_ground_lift,std::max(0.f,max_ground_lift-prior)});
}
}
