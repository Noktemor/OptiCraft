#pragma once
#include "world/generation/Gpu_Fp32_Material.h"
#include <glm/glm.hpp>

// Binary32 CPU counterpart of the shader kernel. Tables are encoded once per
// generator, never per voxel. Compile without fast-math; disable contraction
// even when the surrounding translation unit permits FMA.
#if defined(__clang__)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#elif defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
namespace Worldgen_FP32 {
using glm::clamp;
using uint = uint32_t;
class Kernel {
    using vec3 = glm::vec3;
    using ivec3 = glm::ivec3;
    struct LatticeNode { glm::vec4 delta; glm::ivec4 offsets, next; };
    std::array<int32_t,2048> permutation{};
    std::array<glm::vec4,2048> gradients{};
    std::vector<LatticeNode> nodes;
    std::array<int32_t,8> starts{};
public:
    bool initialize(const Gpu_Noise_Tables& tables) {
        std::array<Gpu_Fp32_Material::Gradient,2048> g;
        std::vector<Gpu_Fp32_Material::Node> n;
        if(!Gpu_Fp32_Material::encode(tables,g,n))return false;
        permutation=tables.permutation; starts=tables.starts;
        nodes.clear();nodes.reserve(n.size());
        for(size_t i=0;i<g.size();++i)gradients[i]={g[i].x,g[i].y,g[i].z,0.f};
        for(const auto& v:n)nodes.push_back({{v.dx,v.dy,v.dz,0.f},
            {v.offsets[0],v.offsets[1],v.offsets[2],v.offsets[3]},
            {v.next[0],v.next[1],v.next[2],v.next[3]}});
        return true;
    }
#define WG_IDS const std::array<uint32_t,10>& ids
#define precise
#define WG_CONST const
#include "shared/OpenSimplex_FP32.inl"
#undef WG_CONST
#undef precise
#undef WG_IDS
};
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
