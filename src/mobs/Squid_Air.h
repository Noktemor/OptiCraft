#pragma once
#include "mobs/Environmental_Death.h"
#include <algorithm>
#include <cmath>
namespace Squid_Air {
// The normal mob owner updates at 20 Hz. Store elapsed dry seconds on its
// existing time field, but quantize each fixed tick to prevent accumulating
// float error around the first damage pulse.
inline constexpr int reserve_ticks=300,pulse_ticks=20;
inline constexpr float damage=2.f;
inline unsigned saved_ticks(float dry,unsigned limit)noexcept{
    return unsigned(std::lround(std::clamp(std::isfinite(dry)?dry:0.f,0.f,float(limit)/20.f)*20.f));
}
inline bool fish_step(float& dry,float dt,Environmental_Death::Water_Space space)noexcept{
    using S=Environmental_Death::Water_Space;
    if(space==S::Wet){dry=0;return false;}
    if(space==S::Unknown||!std::isfinite(dt)||dt<=0)return false;
    const auto ticks=std::min(60u,saved_ticks(dry,60)+unsigned(std::lround(std::min(dt,60.f)*20)));
    dry=float(ticks)/20.f;return ticks==60;
}
inline int step(float& dry,float dt,Environmental_Death::Water_Space space)noexcept{
    using S=Environmental_Death::Water_Space;
    if(space==S::Wet){dry=0;return 0;}
    if(space==S::Unknown||!std::isfinite(dt)||dt<=0)return 0;
    const int ticks=std::clamp(int(std::lround(std::clamp(dry,0.f,16.f)*20)),0,reserve_ticks+pulse_ticks-1)
        +int(std::lround(std::min(dt,60.f)*20));
    const int pulses=std::max(0,ticks-reserve_ticks)/pulse_ticks;
    dry=float(ticks-pulses*pulse_ticks)/20.f;
    return pulses;
}
}
