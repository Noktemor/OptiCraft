#pragma once
#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <cmath>

namespace Chunk_Residency {
// Protected by the existing generation queue lock. The atomic active flag is
// published only after this immutable identity is installed. A speculative
// producer is not the real consumer's ticket; it only gates duplicate work.
struct Region_Probe_Owner {
    int64_t key=0;
    uint64_t generation=0;
    constexpr bool blocks(bool active,int64_t candidate,uint64_t epoch)const noexcept {
        return active&&key==candidate&&generation==epoch;
    }
};
inline constexpr bool region_prep_eligible(bool speculative,int priority,size_t pending,
        bool probeActive,const Region_Probe_Owner& owner,int64_t key,uint64_t generation)noexcept{
    if(speculative)return !probeActive&&(priority<0||pending<=8);
    return !owner.blocks(probeActive,key,generation);
}
// Bits 1/2 agree with World_Generator's cave/river region contracts.
// Below zero V8+ block fill cannot consult rivers; surface, marine and
// structure overlays which can query hydrology are kept conservatively in
// the river group. Allow the decoration overhang above the cave ceiling.
inline constexpr uint8_t region_parts_for_layer(int y,int height,int caveMin,int caveMax,int decorationMargin,int algorithm)noexcept{
    if(algorithm<8)return 3;
    const int64_t lo=int64_t(y)*height,hi=lo+height-1;
    uint8_t mask=0;
    if(hi>=caveMin&&lo<=int64_t(caveMax)+decorationMargin)mask|=1;
    if(hi>=0)mask|=2;
    return mask;
}
struct Forecast_Vertical_Span { int lo,hi; };
inline Forecast_Vertical_Span region_forecast_vertical(int cy,int half,int minY,int maxY,int height,
        double velocity,double horizon)noexcept{
    const int span=maxY-minY;
    const double lead=std::abs(velocity)*std::max(0.,horizon)/height;
    // Symmetric conservative halo (also covers a reversal). Non-finite
    // motion must broaden, not suppress a potentially relevant forecast.
    const int pad=std::isfinite(lead)?int(std::min(double(span),std::ceil(lead))):span;
    const int64_t extent=int64_t(std::max(0,half))+pad;
    const int64_t center=std::clamp(cy,minY,maxY);
    return {int(std::max(int64_t(minY),center-extent)),int(std::min(int64_t(maxY),center+extent))};
}
inline constexpr bool region_waiter_ready(uint8_t required,uint8_t missing)noexcept{
    return (required&missing)==0;
}
inline constexpr bool region_handoff_ready(uint8_t missing,uint8_t outstanding)noexcept{
    return missing==0&&outstanding==0;
}
}
