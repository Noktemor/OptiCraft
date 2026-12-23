#pragma once

#include <algorithm>

namespace Tide_Tread {
    inline constexpr int maximum_rank=3;

    // Changes only the swimmer's contribution to horizontal movement.
    // The liquid solver still applies environmental flow/impulse separately.
    constexpr float horizontal_drag(float base,int rank,bool on_ground) noexcept {
        const float fraction=float(std::clamp(rank,0,maximum_rank))/float(maximum_rank);
        return base+(1.f-base)*fraction*(on_ground?1.f:.5f);
    }
}
