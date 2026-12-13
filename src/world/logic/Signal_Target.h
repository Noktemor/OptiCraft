#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

namespace Signal_Target {
inline constexpr uint8_t arrow_ticks=20;
inline constexpr uint8_t other_ticks=8;
struct Impact {glm::ivec3 cell;uint8_t level;};

// Hit is on the physical face, not at the pre-contact projectile center.
inline uint8_t strength(glm::vec3 local){
    if(!std::isfinite(local.x)||!std::isfinite(local.y)||!std::isfinite(local.z))return 0;
    std::array<float,3> d{std::abs(local.x-.5f),std::abs(local.y-.5f),std::abs(local.z-.5f)};
    std::sort(d.begin(),d.end());
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::ceil(15.f*(1.f-2.f*std::min(d[1],.5f)))),1,15));
}
} // namespace Signal_Target
