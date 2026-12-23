#pragma once
#include <cstdint>

namespace Storm_Raid {
inline constexpr unsigned warning_ticks=24; // 1.2 game seconds
inline constexpr float approach_radius=6.7f, retreat_radius=8.1f;
inline constexpr float approach_height=2.1f, safe_spawn_distance=4.7f;
inline constexpr unsigned rider_count=2, hostile_cap_before=126;
// Independent of the weather generator; a natural offer, not an arbitrary
// flash or an administrative weather command, is required.
constexpr bool picked(uint32_t shape_seed,uint64_t ordinal,bool directed) noexcept {
    return !directed&&ordinal!=0&&(shape_seed&7u)==1u;
}
constexpr uint64_t identity(uint32_t seed,uint64_t ordinal) noexcept {
    return (uint64_t(seed)<<32u)|uint64_t(uint32_t(ordinal));
}
} // namespace Storm_Raid
