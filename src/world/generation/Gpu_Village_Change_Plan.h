#pragma once
#include "world/generation/Gpu_Village_Change_Propagation.h"
#include "world/generation/Gpu_Village_Parity_Reference.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

// Stage190: an allocation-free invalidation plan derived from the fence-
// certified GPU change footprint. It is NOT an instruction to publish a chunk.
// The owner must apply this plan only *after* successful authority transfer.
namespace Gpu_Village_Change_Plan {
using Gpu_Village_Parity_Reference::ChunkKey;
using Gpu_Village_Change_Propagation::Footprint;
struct Neighbor {
    ChunkKey chunk{};
    bool remesh=false,blocklight=false,skylight=false;
};
struct Plan {
    std::array<Neighbor,27> near{};
    uint32_t count=0,remesh_count=0,blocklight_count=0,skylight_count=0;
    // A vertical skylight source change may affect every lower chunk in the
    // same X/Z column (and nearby columns reachable by 15-block flood light).
    // Do not stop at the 27 immediate neighbours when this is true.
    bool rescan_skylight_below=false;
    int32_t source_y=0,min_y=0;
};
inline std::optional<Plan> make(ChunkKey source,const Footprint& f,
                                int32_t worldMinChunkY,int32_t worldMaxChunkY)noexcept {
    if(!f.coherent()||worldMinChunkY>worldMaxChunkY||
       source.y<worldMinChunkY||source.y>worldMaxChunkY)return std::nullopt;
    Plan p{};
    p.source_y=source.y;p.min_y=worldMinChunkY;
    p.rescan_skylight_below=f.needs_skylight_recompute();
    if(!f.changed())return p;
    for(int dy=-1;dy<=1;++dy)
        for(int dz=-1;dz<=1;++dz)
            for(int dx=-1;dx<=1;++dx){
                const int64_t x=int64_t(source.x)+dx;
                const int64_t y=int64_t(source.y)+dy;
                const int64_t z=int64_t(source.z)+dz;
                if(x<std::numeric_limits<int32_t>::min()||x>std::numeric_limits<int32_t>::max()||
                   z<std::numeric_limits<int32_t>::min()||z>std::numeric_limits<int32_t>::max()||
                   y<worldMinChunkY||y>worldMaxChunkY)continue;
                const bool geometry=f.affects_geometry_neighbor(dx,dy,dz);
                const bool light=f.affects_blocklight_neighbor(dx,dy,dz);
                const bool sky=f.affects_sky_neighbor(dx,dy,dz);
                if(!geometry&&!light&&!sky)continue;
                p.near[p.count++]={{int32_t(x),int32_t(y),int32_t(z)},geometry,light,sky};
                p.remesh_count+=uint32_t(geometry);
                p.blocklight_count+=uint32_t(light);
                p.skylight_count+=uint32_t(sky);
            }
    return p;
}
} // namespace Gpu_Village_Change_Plan
