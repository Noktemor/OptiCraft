#pragma once

namespace Lucky_Float {
inline constexpr unsigned first_junk=85,first_treasure=95;
constexpr int level_or_zero(int rank) noexcept {return rank>=1&&rank<=3?rank:0;}

// Move only the high tail of junk into the existing treasure bucket. The
// variant draw, the chance of fish, and every ineligible pool stay unchanged.
constexpr unsigned loot_roll(unsigned roll,int rank,bool open) noexcept {
    const unsigned shift=2u*static_cast<unsigned>(level_or_zero(rank));
    return open&&roll>=first_treasure-shift&&roll<first_treasure?first_treasure:roll;
}
}
