#pragma once

#include <cmath>
#include <numbers>

namespace Wayfarer_Compass {
inline constexpr int frame_count=16;
inline constexpr int idle_frame=frame_count;

// Planar camera-right vector is maintained even when looking up or down.
// Clockwise frames start at screen-forward, with right rounding to frame 4.
inline int frame(bool bearing_available, double dx, double dz, double right_x, double right_z) {
    if(!bearing_available||!std::isfinite(dx)||!std::isfinite(dz)||
       !std::isfinite(right_x)||!std::isfinite(right_z)||
       std::hypot(dx,dz)<0.5||std::hypot(right_x,right_z)<0.001) return idle_frame;
    const double right=dx*right_x+dz*right_z;
    const double forward=dx*right_z-dz*right_x;
    const auto n=int(std::lround(std::atan2(right,forward)*frame_count/(2.0*std::numbers::pi)));
    return (n+frame_count)%frame_count;
}
}
