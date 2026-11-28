#pragma once
#include "world/generation/Gpu_Worldgen_Data.h"
#include "OpenSimplex2S.h"
#include <unordered_map>
inline bool export_noise_tables(const OpenSimplexEnv* env,const OpenSimplexGradients* grad,Gpu_Noise_Tables& out){
    out={};
    if (!env || !grad) return false;
    const OpenSimplexGradients& g = *grad;
    for (size_t i = 0; i < out.permutation.size(); ++i) {
        out.permutation[i] = g.perm[i];
        out.gradients[i*4+0] = g.permGrad3[i].dx;
        out.gradients[i*4+1] = g.permGrad3[i].dy;
        out.gradients[i*4+2] = g.permGrad3[i].dz;
        out.gradients[i*4+3] = 0.0;
    }
    // Flatten the C library's branching 3D OpenSimplex2S lattice lookup.
    // Both next pointers are needed: branch choice depends on attenuation.
    std::unordered_map<const LatticePoint3D*, int32_t> indices;
    const auto append = [&](const auto& self, const LatticePoint3D* node) -> int32_t {
        if (!node) return -1;
        const auto it = indices.find(node);
        if (it != indices.end()) return it->second;
        const auto index = static_cast<int32_t>(out.nodes.size());
        indices.emplace(node, index);
        out.nodes.emplace_back();
        Gpu_Lattice_Node& target = out.nodes[index];
        target.delta[0] = node->dxr;
        target.delta[1] = node->dyr;
        target.delta[2] = node->dzr;
        target.offsets[0] = node->xrv;
        target.offsets[1] = node->yrv;
        target.offsets[2] = node->zrv;
        // Do not keep a reference across recursive vector reallocation.
        const int32_t failed = self(self, node->nextOnFailure);
        const int32_t succeeded = self(self, node->nextOnSuccess);
        out.nodes[index].next[0] = failed;
        out.nodes[index].next[1] = succeeded;
        return index;
    };
    for (int oct = 0; oct < 8; ++oct) {
        out.starts[oct] = append(append, env->LOOKUP_3D[oct]);
    }
    return out.nodes.size() <= 128;
}
