#pragma once

#include <algorithm>
#include <cstdint>

namespace Water_Call {
inline constexpr int max_level=3;

constexpr const char* roman(int level) noexcept {
    constexpr const char* labels[]{"I","II","III"};
    return labels[std::clamp(level,1,max_level)-1];
}

constexpr int level_or_zero(int level) noexcept {
    return level>=1&&level<=max_level?level:0;
}

// Scale a single ordinary draw of 100..600 ticks without drawing again
// or touching the separate bite window, weather clock or catch selection.
constexpr unsigned wait_ticks(unsigned base,int level) noexcept {
    constexpr unsigned reduction_percent[]{0,20,35,50};
    return base-static_cast<unsigned>(std::uint64_t{base}*reduction_percent[level_or_zero(level)]/100u);
}
}
