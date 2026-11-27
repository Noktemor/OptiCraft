#pragma once
#include "world/generation/Gpu_Village_Layout.h"
#include <cstdint>
#include <span>
#include <type_traits>

// A village cell's candidate is computed on GPU from (seed, cell coordinates).
// After phase 0 the height/river provider resolves the 9 explicit samples.
// Phase 1 accepts/rejects the candidate and emits a Stage161-compatible Site.
namespace Gpu_Village_Sites {
inline constexpr uint32_t samples_per_cell=9;
inline constexpr uint32_t local_size=64, max_cells=1024;
inline constexpr uint32_t query_phase=0,resolve_phase=1;
// Excludes positions where +/-10 sampling would overflow signed 32-bit world coordinates.
inline constexpr int32_t min_cell=-6710886, max_cell=6710885;
struct alignas(16) Cell {int32_t cell_x,cell_z;uint32_t seed;int32_t sea_level;};
struct alignas(16) Candidate {int32_t x,z,radius,active;};
struct alignas(16) Query {int32_t x,z,reserved0,reserved1;};
struct Response {int32_t height,river;};
// Layout-compatible with Gpu_Village_Layout::Site (Stage161).
using Site = Gpu_Village_Layout::Site;
struct Push {uint32_t count,phase;};
static_assert(sizeof(Cell)==16 && sizeof(Candidate)==16 && sizeof(Query)==16 && sizeof(Response)==8 && sizeof(Site)==16 && sizeof(Push)==8);
static_assert(std::is_trivially_copyable_v<Site> && std::is_standard_layout_v<Site>);
constexpr uint32_t groups(uint32_t count) noexcept {return (count+local_size-1)/local_size;}
inline bool valid(Cell c) noexcept {
    return c.cell_x>=min_cell && c.cell_x<=max_cell && c.cell_z>=min_cell && c.cell_z<=max_cell
        && c.sea_level>=-1024 && c.sea_level<=1024;
}
inline bool prepare(std::span<const Cell> cells,uint32_t phase,Push& out) noexcept {
    if(cells.empty() || cells.size()>max_cells || phase>resolve_phase)return false;
    for(Cell c:cells)if(!valid(c))return false;
    out={uint32_t(cells.size()),phase};return true;
}
// Dispatch (groups(count),1,1). Required barriers after phase 0 and after
// uploading responses (shader storage read/write); phases may be split over jobs.
// A zeroed Site means inactive. Compact nonzero results before Stage161 dispatch.
// No full live pipeline integration in this interface.
}
