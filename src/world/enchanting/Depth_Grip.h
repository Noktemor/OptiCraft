#pragma once

#include "world/blocks/Block_Types.h"

namespace Depth_Grip {
    inline constexpr float free_waterline=7.f/8.f;
    inline constexpr float underwater_speed=.5f;

    constexpr bool below_waterline(float local_y,uint8_t meta,bool column_above,bool waterlogged) noexcept {
        const int level=meta&Block_Meta::fluid_level_mask;
        const bool falling=(meta&Block_Meta::fluid_falling_bit)!=0;
        const float surface=column_above?1.f:waterlogged||falling||level==0?free_waterline:(8-level)/9.f;
        return local_y>=0.f&&local_y<surface;
    }
    // Seconds of dry-equivalent mining work, not a wall-clock deadline.
    constexpr float work_seconds(float dt,bool submerged_without_grip) noexcept {
        return submerged_without_grip?dt*underwater_speed:dt;
    }
}
