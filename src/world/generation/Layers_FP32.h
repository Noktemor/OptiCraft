#pragma once
#include "world/generation/Climate_FP32.h"
#include "world/generation/Gpu_Layer_Data.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
namespace Worldgen_FP32 {
using uint=uint32_t;
using glm::umulExtended;
class Layers {
    using uvec2=glm::uvec2;
    using Terrain=Gpu_Climate_Dispatch::Terrain;
    uint seed,single_biome,selected_biome;
public:
    Layers(uint worldSeed,bool single,uint selected):seed(worldSeed),single_biome(single),selected_biome(selected){}
#define WG_LAYER_CONST static constexpr
#define precise
#include "shared/Layers_FP32.inl"
#undef precise
#undef WG_LAYER_CONST
    Gpu_Layer_Dispatch::Layer evaluate(Terrain t,int x,int z){
        uint biome=classify(t);
        return {t.height,biome,biome>=B_Count?0xffffffffu:surfaceBlock(t,biome,x,z)|(mantleBlock(t,biome)<<16),0};
    }
};
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
