#pragma once
#include "world/generation/Gpu_Village_Sites.h"
#include <cstdint>
#include <span>
#include <type_traits>

// Stage 163: deterministic, GPU-only stable compaction from Stage162 accepted
// site slots to the Stage161 site buffer. No GPU->CPU count readback is needed:
// the compact shader also emits both VkDispatchIndirectCommand records.
namespace Gpu_Village_Compact {
inline constexpr uint32_t max_cells=Gpu_Village_Sites::max_cells;
inline constexpr uint32_t threads=256;
inline constexpr uint32_t max_scan=max_cells;
inline constexpr uint32_t stage161_groups_x=Gpu_Village_Layout::groups_x;
struct Push {uint32_t count;};
struct Dispatch {uint32_t x,y,z;}; // VkDispatchIndirectCommand: exactly three uint32_t
struct DispatchPair {Dispatch query,resolve;};
struct alignas(16) Statistics {uint32_t accepted,input_count,unused0,unused1;};
using Site=Gpu_Village_Layout::Site;
static_assert(sizeof(Site)==16 && sizeof(Push)==4 && sizeof(Dispatch)==12 &&
              sizeof(DispatchPair)==24 && sizeof(Statistics)==16);
static_assert(std::is_standard_layout_v<DispatchPair> && std::is_trivially_copyable_v<DispatchPair>);
inline bool prepare(std::span<const Gpu_Village_Sites::Cell> cells, Push& out) noexcept {
    Gpu_Village_Sites::Push stage162{};
    if(!Gpu_Village_Sites::prepare(cells,Gpu_Village_Sites::resolve_phase,stage162))return false;
    out={stage162.count};return true;
}
// Execute exactly one group: vkCmdDispatch(cmd,1,1,1) with push count.
// binding 0 = Stage162 Accepted Site[>=count] (SSBO, read)
// binding 1 = contiguous Stage161 Site[max_cells] (SSBO, write)
// binding 2 = DispatchPair (storage+INDIRECT_BUFFER, 24 bytes)
// binding 3 = Statistics (SSBO, 16 bytes)
// Before this pass: COMPUTE_SHADER/SHADER_WRITE -> COMPUTE_SHADER/SHADER_READ.
// After it: COMPUTE_SHADER/SHADER_WRITE -> DRAW_INDIRECT/INDIRECT_COMMAND_READ,
// and -> COMPUTE_SHADER/SHADER_READ for the compact Site buffer.
// Stage161 uses push {count=max_cells,phase=0/1} and vkCmdDispatchIndirect
// with offsets 0 and 12. Zero accepted sites yields y=0 (no work).
// Do not compact across batches unless batch outputs have disjoint storage;
// all slots beyond Statistics.accepted are undefined/stale, never dispatch them.
}
