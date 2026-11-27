#pragma once
#include "world/generation/Gpu_Village_Layout.h"
#include <cstdint>
#include <type_traits>

// Stage 171: deterministic GPU-only stream of valid road/building placements.
// Stage161 Result is also the command ABI (x,y,z,code). No CPU materialization
// or host-side prefix calculation; in each site, entries are slot-order stable.
namespace Gpu_Village_Result_Commands {
inline constexpr uint32_t max_sites=128;
inline constexpr uint32_t slots_per_site=Gpu_Village_Layout::slots;
inline constexpr uint32_t max_commands=max_sites*slots_per_site;
using Command=Gpu_Village_Layout::Result;
struct alignas(16) Summary {uint32_t commands,sites,overflow,reserved;};
struct Push {uint32_t capacity;};
static_assert(sizeof(Command)==16 && sizeof(Summary)==16 && sizeof(Push)==4);
static_assert(std::is_standard_layout_v<Command> && std::is_trivially_copyable_v<Command>);
}
