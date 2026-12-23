#pragma once
#include <cmath>
namespace Beacon_Arrow {
inline constexpr float duration = 10.0f;
inline constexpr float view_limit = 48.0f;
inline constexpr unsigned max_markers_per_view = 8;
inline bool direct_player(bool survival, bool spectator, bool live_player, bool proved_contact,
                          bool automated, float target_distance, float segment_length) noexcept {
    return survival && !spectator && live_player && proved_contact && !automated &&
           std::isfinite(target_distance) && std::isfinite(segment_length) &&
           target_distance >= 0.f && target_distance <= segment_length + .003f;
}
inline bool landed(bool authorized, float before, float after, bool died) noexcept {
    return authorized && !died && after > 0.f && after < before;
}
}
