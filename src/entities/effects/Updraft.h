#pragma once
#include <algorithm>
#include <cmath>

namespace Updraft {
inline constexpr float duration=4.f;
inline constexpr float rise_speed=1.2f;
inline constexpr float max_nominal_rise=duration*rise_speed;
inline bool eligible(bool survival,bool riding,bool gliding,bool flying,bool wet,bool web) noexcept {
    return survival&&!riding&&!gliding&&!flying&&!wet&&!web;
}
inline float velocity(float prior,float gravity,float dt,float remaining,bool eligible) noexcept {
    if(!std::isfinite(dt)||dt<=0.f)return prior;
    if(!eligible||!(remaining>0.f))return prior+gravity*dt;
    const float lift=std::min(remaining,dt);
    // Lift itself is capped at a gentle target speed; preserve stronger real
    // impulses. Gravity goes back to normal even within a fractional last step.
    return std::max(rise_speed,prior+gravity*lift)+gravity*(dt-lift);
}
}
