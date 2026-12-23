#pragma once
#include <cmath>
#include <cstddef>
#include <glm/glm.hpp>
#include <optional>

namespace Sword_Sweep {
inline constexpr float player_radius=3.25f, primary_radius=1.75f, height_limit=1.15f;
inline constexpr std::size_t max_targets=3;

constexpr int level_or_zero(int level) noexcept {return level>=1&&level<=3?level:0;}
constexpr float damage(int level) noexcept {return float(1+level_or_zero(level));}
inline bool steady_speed(float horizontal_speed,float walking_speed) noexcept {
    return std::isfinite(horizontal_speed)&&std::isfinite(walking_speed)&&
           horizontal_speed>=0.f&&walking_speed>0.f&&horizontal_speed<=walking_speed*1.08f;
}
inline bool finite(glm::vec3 a) noexcept {return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}

// Eligibility is measured at the feet, not by the width of a large hitbox.
// The simulation must separately check line of sight to the victim's body.
inline std::optional<float> distance_rank(glm::vec3 feet,glm::vec3 facing,
                                         glm::vec3 primary,glm::vec3 secondary) noexcept {
    if(!finite(feet)||!finite(facing)||!finite(primary)||!finite(secondary))return {};
    const auto a=secondary-feet,b=secondary-primary;
    if(std::abs(a.y)>height_limit||std::abs(b.y)>height_limit)return {};
    const float relative=a.x*a.x+a.z*a.z,cluster=b.x*b.x+b.z*b.z;
    if(relative<=.0001f||relative>player_radius*player_radius||cluster>primary_radius*primary_radius)return {};
    const float length=facing.x*facing.x+facing.z*facing.z;
    const float dot=a.x*facing.x+a.z*facing.z;
    if(!std::isfinite(length)||!std::isfinite(dot)||length<=.000001f||dot<=0.f||
       dot*dot<.25f*relative*length)return {};
    return cluster; // smaller means nearer the actual direct hit
}
}
