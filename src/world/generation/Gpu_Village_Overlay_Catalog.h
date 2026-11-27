#pragma once
#include "world/generation/Gpu_Village_Result_Commands.h"
#include <array>
#include <cstdint>
#include <vector>

// Stage174: once-per-world immutable GPU template table. Four templates
// referenced by Stage161 result codes: Oak=0, Birch=1, Farm=2, Well=3.
// GLSL std430 ABI: 12 ivec4 descriptors (3 per template), followed by
// packed ivec4 records sorted by local pivot-relative x,y,z. Each descriptor:
// (min_x,min_y,min_z,0), (max_x,max_y,max_z,0), (begin,end,0,0).
class Structure_Pack;
namespace Gpu_Village_Overlay_Catalog {
inline constexpr uint32_t template_count=4;
inline constexpr uint32_t descriptor_words=template_count*3*4;
inline constexpr uint32_t max_filtered_commands=768;
inline constexpr uint32_t filter_flags_invalid=1,filter_flags_overflow=2;
struct alignas(16) Vec4 {int32_t x,y,z,w;};
static_assert(sizeof(Vec4)==16);
struct alignas(16) FilterStats {uint32_t count,flags,sites,source_count;};
static_assert(sizeof(FilterStats)==16);
struct Pack {
    std::vector<Vec4> words;
    [[nodiscard]] bool ready()const noexcept {return words.size()>template_count*3;}
};
bool build(const Structure_Pack& structures,Pack& output);
}
