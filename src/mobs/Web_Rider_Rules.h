#pragma once
#include <cstdint>

namespace Web_Rider {
constexpr uint32_t night_interval=6;
constexpr unsigned retry_ticks=60;

constexpr bool night_due(uint32_t seed, int day, int claimed_day) noexcept {
    if(day<0 || day<=claimed_day)return false;
    const auto phase=(seed*0x9e3779b1u)%night_interval;
    return (uint32_t(day)%night_interval+phase)%night_interval==0;
}
constexpr uint64_t identity(uint32_t seed,int day) noexcept {
    // One pair per save/night. No random sequence shared with solitary enemies.
    return (uint64_t(seed)<<32u)|uint64_t(uint32_t(day)+1u);
}
constexpr bool eligible(bool enabled,bool survival,bool alive,bool night,
                        int moon_floor,uint32_t seed,int day,int last) noexcept {
    return enabled&&survival&&alive&&night&&moon_floor<=3&&night_due(seed,day,last);
}
} // namespace Web_Rider
