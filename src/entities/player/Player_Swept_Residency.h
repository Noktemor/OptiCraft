#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <glm/vec3.hpp>
#include "utils/configs/Config_World.h"

// A section read from the procedural generator is not an authoritative
// substitute for a loaded section: a saved edit may change its collision.
// This guard tests the entire swept body, not just the destination corners.
namespace Player_Swept_Residency {
template<class World, class Missing>
bool ready(const World& world, glm::vec3 from, glm::vec3 to, glm::vec3 size,
           float support_depth, Missing&& missing) noexcept {
    constexpr float eps = .001f;
    if(!std::isfinite(support_depth) || support_depth<0.f) return false;
    for (int axis=0;axis<3;++axis)
        if (!std::isfinite(from[axis]) || !std::isfinite(to[axis]) ||
            !std::isfinite(size[axis]) || size[axis]<=2*eps) return false;
    const auto block=[](double x,int& out) noexcept {
        const double y=std::floor(x);
        if (!std::isfinite(y) || y<std::numeric_limits<int>::min() || y>std::numeric_limits<int>::max()) return false;
        out=static_cast<int>(y);
        return true;
    };
    const float r=size.x*.5f;
    int lx,hx,lz,hz;
    if (!block(std::min(from.x,to.x)-r+eps,lx) ||
        !block(std::max(from.x,to.x)+r-eps,hx) ||
        !block(std::min(from.z,to.z)-r+eps,lz) ||
        !block(std::max(from.z,to.z)+r-eps,hz)) return false;
    const double bottom=std::floor(double(std::min(from.y,to.y)+(support_depth>0.f?-support_depth:eps)));
    const double top=std::floor(double(std::max(from.y,to.y)+size.y-eps));
    // Outside the supported vertical world is not an unloaded section.
    const double lo=std::max(bottom,double(Config::world_min_y));
    const double hi=std::min(top,double(Config::world_max_y));
    if (lo>hi) return true;
    const auto a=world.get_chunk_coords_for_world(lx,static_cast<int>(lo),lz);
    const auto b=world.get_chunk_coords_for_world(hx,static_cast<int>(hi),hz);
    const auto nx=int64_t(b.x)-a.x+1, ny=int64_t(b.y)-a.y+1, nz=int64_t(b.z)-a.z+1;
    // Discontinuities (teleports) require a separate destination transaction.
    // Normal 1000 blocks/s stress moves are far below this defensive bound.
    if(nx<1 || ny<1 || nz<1 || nx>4096 || ny>4096 || nz>4096 || nx*ny*nz>4096) return false;
    for(int64_t z=a.z;z<=b.z;++z)
        for(int64_t y=a.y;y<=b.y;++y)
            for(int64_t x=a.x;x<=b.x;++x) {
                if(!world.is_chunk_loaded(int(x),int(y),int(z))) {
                    missing(glm::ivec3(int(x),int(y),int(z)));
                    return false;
                }
            }
    return true;
}
}
