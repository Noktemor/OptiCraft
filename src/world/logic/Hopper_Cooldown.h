// Copper Logic / hopper transfer delay: persistent relative tick representation.
// No IO and no world access on the simulation hot path.
#ifndef OPTICRAFT_HOPPER_COOLDOWN_H
#define OPTICRAFT_HOPPER_COOLDOWN_H
#include <algorithm>
#include <cstdint>
namespace Hopper_Cooldown {
    inline constexpr std::uint8_t transfer_ticks = 8;
    // Java sets seven relative ticks for an already-visited receiver or
    // eight before its same-tick visit (which then decrements to seven).
    // On the absolute game clock these both expire in seven ticks.
    // A receiver not admitted to the current pass retains the eight-tick
    // fallback. Resident_Order tracks the distinction without save changes.
    inline constexpr std::uint8_t incoming_empty_ticks = 7;
    // When a chunk is unloaded, the timer must not continue to count down.
    // Shift the original deadline by precisely the number of unloaded ticks.
    inline std::uint64_t resume_after_unload(std::uint64_t ready_tick,
                                             std::uint64_t unload_tick,
                                             std::uint64_t now_tick) {
        return ready_tick + (now_tick >= unload_tick ? now_tick - unload_tick : 0);
    }
    // Capture a running absolute deadline as a compact, restart-safe remainder.
    inline std::uint8_t remaining(std::uint64_t ready_tick, std::uint64_t now_tick) {
        return ready_tick <= now_tick ? 0 :
            static_cast<std::uint8_t>(std::min<std::uint64_t>(transfer_ticks, ready_tick - now_tick));
    }
    inline std::uint64_t deadline(std::uint64_t now_tick, std::uint8_t ticks) {
        return now_tick + std::min<unsigned>(transfer_ticks, ticks);
    }
}
#endif
