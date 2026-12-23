#pragma once

#include <cmath>

namespace Solar_Clock {
inline constexpr int neutral = 8;
inline constexpr const char* atlas_frames[] = {
    "oc_solar_clock_0", "oc_solar_clock_1", "oc_solar_clock_2", "oc_solar_clock_3",
    "oc_solar_clock_4", "oc_solar_clock_5", "oc_solar_clock_6", "oc_solar_clock_7", "oc_solar_clock_8"
};

// OptiCraft's world-time convention: 0 dawn, .25 noon, .5 dusk, .75 midnight.
// The four landmarks are centered in their bins, so normal time progression
// around a landmark doesn't flicker or depend on where the player stands.
inline int frame(bool has_solar_cycle, double phase) {
    if (!has_solar_cycle || !std::isfinite(phase)) return neutral;
    const double wrapped = phase - std::floor(phase);
    return static_cast<int>(wrapped * neutral + .5) % neutral;
}
}
