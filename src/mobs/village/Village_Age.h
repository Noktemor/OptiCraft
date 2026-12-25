#pragma once
#include <algorithm>
#include <cmath>
namespace Village_Age {
// The R record retains the existing 0..180 maturity coordinate,
// not a wall-clock timestamp. Adults from earlier worlds remain adults.
inline constexpr float adult=180.f,growth_seconds=1200.f;
inline float advance(float age,float dt) noexcept{
    if(!std::isfinite(age))return 0.f;
    age=std::max(0.f,age);
    if(age>=adult||!std::isfinite(dt)||dt<=0.f)return age;
    // Normal simulation is 20 Hz. Reconstitute a tick coordinate before
    // adding a fixed tick so repeated float saves cannot accumulate drift.
    constexpr float total_ticks=growth_seconds*20.f;
    const float elapsed=dt*20.f,whole=std::round(elapsed);
    if(whole>=1.f&&std::abs(elapsed-whole)<.0001f){
        const float old=std::round(age*(total_ticks/adult));
        return std::min(adult,(old+whole)*(adult/total_ticks));
    }
    return std::min(adult,age+dt*(adult/growth_seconds));
}
}
