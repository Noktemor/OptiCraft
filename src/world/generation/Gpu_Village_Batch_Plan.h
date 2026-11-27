#pragma once
#include "world/generation/Gpu_Village_Sites.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

// Stage172: cheap, deterministic host-side INPUT selection only. Nothing
// here determines village existence, coordinates, layout or building type:
// the GPU remains the authoritative producer of those outputs.
namespace Gpu_Village_Batch_Plan {
inline constexpr int cell_blocks=320;
inline constexpr int chunk_blocks=32;
inline constexpr uint32_t maximum=128;
// Start with one 320x320-cell: resident terrain atlas (512 x 32x32)
// cannot generally cover an entire 11x11-cell scan at once. Larger rings
// remain available explicitly once streaming has certified their coverage.
inline constexpr int default_radius=0;
constexpr int64_t floor_div(int64_t value,int64_t divisor)noexcept {
    const auto q=value/divisor;
    return q-int64_t(value%divisor<0);
}
constexpr bool cell_in_bounds(int64_t x,int64_t z)noexcept {
    return x>=Gpu_Village_Sites::min_cell && x<=Gpu_Village_Sites::max_cell &&
           z>=Gpu_Village_Sites::min_cell && z<=Gpu_Village_Sites::max_cell;
}
struct Batch {
    std::array<Gpu_Village_Sites::Cell,maximum> cells{};
    uint32_t size=0;
    std::span<const Gpu_Village_Sites::Cell> view()const noexcept {
        return {cells.data(),size};
    }
};
inline Batch near_chunk(int32_t chunkX,int32_t chunkZ,uint32_t seed,
                        int32_t seaLevel,int radius=default_radius)noexcept{
    Batch batch{};
    if(seaLevel<-1024||seaLevel>1024||radius<0||radius>50)return batch;
    const int64_t centerX=floor_div(int64_t(chunkX)*chunk_blocks,cell_blocks);
    const int64_t centerZ=floor_div(int64_t(chunkZ)*chunk_blocks,cell_blocks);
    const auto add=[&](int64_t x,int64_t z){
        if(batch.size<maximum && cell_in_bounds(x,z))
            batch.cells[batch.size++]={int32_t(x),int32_t(z),seed,seaLevel};
    };
    add(centerX,centerZ);
    // Deterministic square rings, starting north-west then clockwise.
    for(int r=1;r<=radius && batch.size<maximum;++r){
        for(int x=-r;x<=r && batch.size<maximum;++x)add(centerX+x,centerZ-r);
        for(int z=-r+1;z<=r && batch.size<maximum;++z)add(centerX+r,centerZ+z);
        for(int x=r-1;x>=-r && batch.size<maximum;--x)add(centerX+x,centerZ+r);
        for(int z=r-1;z>-r && batch.size<maximum;--z)add(centerX-r,centerZ+z);
    }
    return batch;
}
}
