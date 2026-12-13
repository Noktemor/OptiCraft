#pragma once
#include <cmath>
#include <optional>

namespace Knight_Visual_Fit {
struct Fit {
    float scale=1.f;
    float origin_y=0.f;  // Delta from the physics feet to the GLB origin.
};

inline std::optional<Fit> from_idle_bounds(float bottom,float top,float height) noexcept {
    const float span=top-bottom;
    if(!std::isfinite(bottom)||!std::isfinite(span)||span<.25f||
       !std::isfinite(height)||height<=0.f)return {};
    const float scale=height/span;
    return Fit{scale,-bottom*scale};
}
}
