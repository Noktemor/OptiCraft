#pragma once

#include <cmath>
#include <cstdint>
#include <numbers>

namespace Wayfarer_Compass {
inline constexpr int frame_count=16;
inline constexpr int idle_frame=frame_count;
inline constexpr const char* atlas_frames[frame_count+1]={
    "oc_wayfarer_00","oc_wayfarer_01","oc_wayfarer_02","oc_wayfarer_03",
    "oc_wayfarer_04","oc_wayfarer_05","oc_wayfarer_06","oc_wayfarer_07",
    "oc_wayfarer_08","oc_wayfarer_09","oc_wayfarer_10","oc_wayfarer_11",
    "oc_wayfarer_12","oc_wayfarer_13","oc_wayfarer_14","oc_wayfarer_15","oc_wayfarer_16"
};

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

// The viewer of a wall frame faces against the outward normal. The item
// quad rotates counterclockwise by 45 degrees per stored step; compensate
// that rotation in the clockwise needle atlas, not in the saved frame.
inline int mounted_frame(bool bearing_available,double dx,double dz,
                         double normal_x,double normal_z,uint8_t orientation) {
    const int bearing=frame(bearing_available,dx,dz,normal_z,-normal_x);
    return bearing==idle_frame?idle_frame:(bearing+2*(orientation&7u))%frame_count;
}
}
