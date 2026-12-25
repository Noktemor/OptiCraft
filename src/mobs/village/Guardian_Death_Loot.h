#pragma once
#include <cmath>
#include <cstdint>
#include <istream>
#include <ostream>
#include <limits>
#include <optional>

namespace Guardian_Death_Loot {
struct Death {
    uint64_t id=0;
    bool snow=false;
    float x=0,y=0,z=0;
};
struct Rewards { int iron=0,flowers=0,snowballs=0; };
inline uint64_t mix(uint64_t v) noexcept {
    v^=v>>30;v*=0xbf58476d1ce4e5b9ULL;v^=v>>27;v*=0x94d049bb133111ebULL;return v^(v>>31);
}
// Stable per-world and per-entity rolls. A failed publication or loaded
// pending death must never reroll the reward.
inline Rewards roll(uint32_t seed,uint64_t id,bool snow) noexcept {
    const uint64_t base=mix(id ^ (uint64_t(seed)<<32) ^ 0x60c3f697a3405ad1ULL);
    if(snow)return {0,0,int(mix(base^0x3f936792cc8c444fULL)%16)};
    return {3+int(mix(base^0xa2fcdb563052a405ULL)%3),int(mix(base^0xa76517f3cde91e0bULL)%3),0};
}
inline bool valid(const Death& d,float min_y,float max_y) noexcept {
    return d.id!=0&&d.id!=std::numeric_limits<uint64_t>::max()&&std::isfinite(d.x)&&std::isfinite(d.y)&&std::isfinite(d.z)&&
          std::abs(d.x)<=1.e7f&&std::abs(d.z)<=1.e7f&&d.y>=min_y&&d.y<=max_y;
}
inline void write(std::ostream& out,const Death& d){
    out<<"D "<<d.id<<' '<<unsigned(d.snow)<<' '<<d.x<<' '<<d.y<<' '<<d.z<<'\n';
}
inline std::optional<Death> read(std::istream& in,float min_y,float max_y){
    Death d;unsigned snow;
    if(!(in>>d.id>>snow>>d.x>>d.y>>d.z)||snow>1||!valid(d,min_y,max_y))return {};
    in>>std::ws;if(!in.eof())return {};
    d.snow=snow!=0;return d;
}
}
