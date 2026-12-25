#pragma once
#include <cstdint>

namespace Slime_Habitat {
// Use the game's own 32x32 column grid; independent of region residency,
// exploration order, biome generation and the random state of other mobs.
inline constexpr int column_size=32;
constexpr int column(int x) noexcept {
    const int q=x/column_size;
    return q-(x%column_size<0?1:0);
}
constexpr uint64_t mix(uint64_t n) noexcept {
    n=(n^(n>>30))*0xbf58476d1ce4e5b9ULL;
    n=(n^(n>>27))*0x94d049bb133111ebULL;
    return n^(n>>31);
}
constexpr uint64_t column_hash(uint32_t seed,int x,int z) noexcept {
    const auto key=(uint64_t(uint32_t(column(x)))<<32)|uint32_t(column(z));
    return mix(key ^ mix(uint64_t(seed)+0x593fe2e177d9c1abULL));
}
constexpr bool slime_column(uint32_t seed,int x,int z) noexcept {
    return column_hash(seed,x,z)%10u==0u;
}
constexpr bool cave_site(uint32_t seed,int x,int y,int z,unsigned sky) noexcept {
    return y<40&&sky==0&&slime_column(seed,x,z);
}
// Swamp spawning follows the existing 32-phase moon clock, not a second
// independent calendar. The global special-night light floor remains valid.
constexpr bool swamp_opportunity(bool night,int feet_y,unsigned light,unsigned moon_phase,
                                  unsigned moon_roll,unsigned light_roll) noexcept {
    if(!night||feet_y<=50||feet_y>=70||light>7||moon_phase<1||moon_phase>32||
       moon_roll>=65536u||light_roll>7u)return false;
    const unsigned threshold=(moon_phase-1u)*32768u/31u;
    return moon_roll<threshold&&light<=light_roll;
}
constexpr unsigned tier(uint32_t seed,int x,int z,unsigned attempt) noexcept {
    return unsigned(mix(column_hash(seed,x,z)^mix(uint64_t(attempt)+0x33d4ULL))%3u);
}
}
