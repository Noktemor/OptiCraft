#pragma once
#include <array>
#include <cstdint>

namespace Ridge_Ore_Heights {
    std::uint32_t layeredMaterial(std::uint32_t seed,int x,int y,int z,int depth,
                                  bool badlands,bool forest,const std::array<std::uint32_t,10>& ids);
    bool row32_fast() noexcept;
    bool netherDensity32(float* out,uint32_t large,uint32_t detail,int x,int y,int z);
    // Replace only pending lanes; every other material/decor result is left intact.
    void layeredRow32(uint32_t seed,int x,int y,int z,const int* heights,
                     uint32_t badlands,uint32_t forest,uint16_t pending,
                     const std::array<uint32_t,10>& ids,uint16_t* output);
}
