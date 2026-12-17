#pragma once

#include "world/blocks/Block_Types.h"
#include <algorithm>

namespace Thorn_Crown {
inline constexpr Block_Types item=Block_Types::Thorn_Crown;
inline constexpr int transition_damage=4;
inline constexpr float strength_damage=3.f;
inline constexpr float negative_timer_rate=2.f/3.f; // До +50% длительности, пока венец надет.
inline constexpr float peak_sprint=1.85f;
inline constexpr float ramp_seconds=.85f;

inline float advance_sprint(float previous,float dt,bool sprinting) {
    if (!sprinting) return 0.f;
    return std::clamp(previous+std::max(dt,0.f)/ramp_seconds,0.f,1.f);
}
inline float sprint_factor(float progress) {
    return 1.f+(peak_sprint-1.f)*std::clamp(progress,0.f,1.f);
}
}
