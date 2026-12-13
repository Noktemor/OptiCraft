#pragma once
#include "world/generation/RidgeNoise.hpp"
#include "world/generation/Gpu_Climate_Data.h"
#include <glm/glm.hpp>
#if defined(__clang__)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#elif defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
namespace Worldgen_FP32 {
using glm::clamp;using glm::max;using glm::abs;
class Climate {
    using vec2=glm::vec2;
    struct Lattice {glm::vec4 delta;glm::ivec4 offsets;};
    std::array<int32_t,16384> permutation{};
    bool ridge_noise_=false;
    std::array<glm::vec4,16384> gradients{};
    std::array<Lattice,32> lattice{};
public:
    void useRidgeNoise(bool enabled) noexcept {ridge_noise_=enabled;}
    using Raw=Gpu_Climate_Dispatch::Raw;
    using Terrain=Gpu_Climate_Dispatch::Terrain;
    explicit Climate(const Gpu_Climate_Tables& t){
        permutation=t.permutation;
        for(size_t i=0;i<gradients.size();++i)gradients[i]={t.gradient[i].x,t.gradient[i].y,0,0};
        for(size_t i=0;i<lattice.size();++i)lattice[i]={{t.lattice[i].dx,t.lattice[i].dy,0,0},{t.lattice[i].x,t.lattice[i].y,0,0}};
    }
#define precise
#define WG_INT8(...) {__VA_ARGS__}
#define WG_FLOAT8(...) {__VA_ARGS__}
#define WG_FLOAT9(...) {__VA_ARGS__}
#include "shared/Climate_FP32.inl"
#include "shared/Terrain_FP32.inl"
#undef WG_INT8
#undef WG_FLOAT8
#undef WG_FLOAT9
#undef precise
    int height(int x,int z,int low,int high){
        Raw r{};for(int f=0;f<8;++f)r.value[f]=sampleField(f,float(x),float(z));
        return int(std::floor(heightAt(r,low,high)));
    }
};
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
