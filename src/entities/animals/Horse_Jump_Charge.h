#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
namespace Horse_Jump_Charge {
inline constexpr float peak_seconds=.5f;
inline constexpr float minimum_speed=6.8f;
constexpr float power(float held) noexcept {
    if(held<=peak_seconds)return std::clamp(held/peak_seconds,0.f,1.f);
    return .8f+.2f/(1.f+(held-peak_seconds)/.05f);
}
struct State {
    float seconds=0.f;
    bool charging=false;
    void reset() noexcept {seconds=0.f;charging=false;}
    float progress() const noexcept {return charging?power(seconds):0.f;}
    // Press and release may both arrive before a simulation tick. A tap
    // still jumps, but UI focus loss, airborne state and dismount cancel it.
    std::optional<float> advance(float dt,bool active,bool grounded,bool pressed,bool held) noexcept {
        if(!active||!grounded||!std::isfinite(dt)||dt<=0.f){reset();return {};}
        if(pressed&&!charging){charging=true;seconds=0.f;}
        if(!charging)return {};
        if(held){seconds=std::min(30.f,seconds+dt);return {};}
        const float p=power(seconds);reset();return p;
    }
};
constexpr float speed(float p,float maximum) noexcept {
    return minimum_speed+(maximum-minimum_speed)*std::clamp(p,0.f,1.f);
}
}
