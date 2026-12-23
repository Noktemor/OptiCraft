#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Skeleton_Wake {
enum class Rest : uint8_t { None=0, Seated=1, Lying=2 };
inline constexpr float approach_radius=5.5f;
inline constexpr float rise_seconds=1.48f;

inline bool can_approach(float distance_squared,float vertical_distance,bool visible) noexcept{
    return visible && distance_squared<=approach_radius*approach_radius && std::abs(vertical_distance)<=2.4f;
}
struct State {
    Rest pose=Rest::None;
    float elapsed=-1.f;
    bool active() const noexcept{return pose!=Rest::None;}
    bool dormant() const noexcept{return active()&&elapsed<0.f;}
    Rest saved() const noexcept{return dormant()?pose:Rest::None;}
    float progress() const noexcept{return active()?std::clamp(elapsed/rise_seconds,0.f,1.f):1.f;}
    void arm(Rest p) noexcept{pose=p;elapsed=-1.f;}
    void request() noexcept{if(dormant())elapsed=0.f;}
    void tick(float dt) noexcept{
        if(!active()||elapsed<0.f||!std::isfinite(dt)||dt<=0.f)return;
        elapsed+=dt;
        if(elapsed>=rise_seconds){pose=Rest::None;elapsed=-1.f;}
    }
};
}
