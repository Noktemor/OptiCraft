#pragma once
#include <algorithm>
// The visible riser of a coarse macro-voxel represents a slope, not
// necessarily a literal vertical exposed slice of the precise terrain.
// Top cover follows gentle coarse slopes; steep cliffs retain soil/rock.
// Exact near footprints, water and cave cuts never take this path.
constexpr bool far_terrace_ground_cover(bool cover,bool water,bool cave,int run,float rise) noexcept{
    return cover&&!water&&!cave&&run>=4&&rise>0.f&&
        rise<=std::clamp(float(run)*.75f,2.f,24.f);
}
