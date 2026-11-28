#pragma once
#include <cstdint>
namespace Gpu_Native_Flora {
inline constexpr uint32_t village_words=7652u,ocean_words=1296u*4u,sky_words=2304u*16u,ground_words=2304u*4u,glow_words=2304u*32u*4u,scene_words=4u+2304u*2u;
inline constexpr uint32_t ground_offset=village_words+ocean_words+sky_words,glow_offset=ground_offset+ground_words,scene_offset=glow_offset+glow_words;
static_assert(ground_offset==49700u&&glow_offset==58916u&&scene_offset==353828u);
inline constexpr uint32_t scene_tag=0x80003fffu,sky_tag=0x80003000u,ocean_tag=0x80002000u,village_tag=0x80000400u,plant_tag=0x80000800u,cactus_tag=0x80001000u;
inline bool marker(uint32_t word)noexcept{return (word&0x8000f000u)==sky_tag||(word&0x8000f800u)==ocean_tag||(word&0x8000ffffu)==village_tag||(word&0x8000ffffu)==plant_tag||(word&0x8000ffffu)==cactus_tag;}
}
