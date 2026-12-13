#pragma once
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <array>
#include <cstddef>

// Absolute elevations for the expanded OptiCraft world. This changes where
// the existing continuous vein fields are sampled, not how their shapes join.
namespace Ridge_Ore_Heights {
constexpr float cutoff(float weight,float peak,float tail) noexcept {
    if(weight<=0.f)return 3.f;  // outside support: skip noise entirely
    const float fade=1.f-weight;
    // Most of the range has a gradual rarity gradient. Near the edge,
    // run out the last positive tail before the support ends.
    const float edge=std::max(0.f,(fade-.84f)/.16f);
    return peak+(tail-peak)*fade+1.15f*edge*edge;
}
constexpr float tent(int y,int low,int peak,int high) noexcept {
    if(y<=low || y>=high)return 0.f;
    if(y<=peak)return float(y-low)/float(peak-low);
    return float(high-y)/float(high-peak);
}
struct Profile {
    float coal,copper,iron,lapis,gold,badlands_gold,diamond,rare;
};
constexpr Profile make(int y) noexcept {
    const float coal=std::max(tent(y,-32,112,512),.85f*tent(y,88,236,512));
    const float copper=tent(y,-120,44,224);
    const float iron=std::max({(.31f*tent(y,-257,-256,512)),tent(y,-220,-24,126),
                               .92f*tent(y,32,232,512)});
    const float lapis=std::max(tent(y,-224,-30,128),.38f*tent(y,-245,-76,136));
    const float gold=std::max(tent(y,-240,-92,64),.46f*tent(y,-256,-230,-106));
    const float badlands=std::max(gold,.92f*tent(y,-8,112,384));
    const float diamond=y>=0||y < -256 ? 0.f : std::min(1.f,float(-y)/224.f);
    const float rare=y>=-144||y < -256 ? 0.f : std::min(1.f,float(-144-y)/96.f);
    return {cutoff(coal,.798f,1.00f),cutoff(copper,.869f,1.01f),
            cutoff(iron,.759f,.975f),cutoff(lapis,.905f,1.026f),
            cutoff(gold,.882f,1.001f),cutoff(badlands,.872f,1.001f),
            cutoff(diamond,.931f,1.05f),cutoff(rare,.962f,1.075f)};
}
inline constexpr auto profiles=[]{
    std::array<Profile,Config::world_max_y-Config::world_min_y+1> p{};
    for(std::size_t i=0;i<p.size();++i)p[i]=make(int(i)+Config::world_min_y);
    return p;
}();
}
