#pragma once
#include "world/generation/OpenSimplex_FP32.h"
#include <stdexcept>
#include "world/generation/Ridge_Ore_Row.h"
#include "world/generation/Climate_FP32.h"
#if defined(__clang__)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#elif defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
namespace Worldgen_FP32 {
using glm::min;using glm::floatBitsToUint;using glm::uintBitsToFloat;
class Dimensions {
 using vec3=glm::vec3;
 Kernel terrain_,caves_;Climate& climate_;
 float dimensionNoise3(int f,vec3 p){return (f==0?terrain_:caves_).open_simplex3(p);}
 float dimensionNoise2(int f,float x,float z){return climate_.noise2d(f==0?5:6,x,z);}
public:
 bool netherDensity32(float* out,int x,int y,int z) {
     return Ridge_Ore_Heights::netherDensity32(out,terrain_.ridgeOreSeed(),caves_.ridgeOreSeed(),x,y,z);
 }
 void useRidgeNoise(bool enabled) noexcept {terrain_.useRidgeNoise(enabled);caves_.useRidgeNoise(enabled);}
 Dimensions(Climate& climate,const Gpu_Noise_Tables& terrain,const Gpu_Noise_Tables& caves):climate_(climate){if(!terrain_.initialize(terrain)||!caves_.initialize(caves))throw std::runtime_error("FP32 dimension tables");}
#define precise
#define WG_DIM_IDS const std::array<uint32_t,23>& ids
#include "shared/Rift_Structures.inl"
#include "shared/Dimension_FP32.inl"
#undef WG_DIM_IDS
#undef precise
};
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
