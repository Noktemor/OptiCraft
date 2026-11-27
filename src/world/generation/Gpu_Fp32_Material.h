#pragma once
#include "world/generation/Gpu_Worldgen_Data.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

// FP32 wire ABI for the material-only Vulkan compute pass. These values are
// converted before upload; the legacy FP64 ABI stays untouched for old worlds.
namespace Gpu_Fp32_Material {
struct alignas(16) Gradient { float x,y,z,w; };
struct alignas(16) Node {
    float dx,dy,dz,dw;
    int32_t offsets[4];
    int32_t next[4];
};
struct alignas(16) Column {
    float height;
    int32_t exact_height_floor;
    uint32_t biome;
    uint32_t padding;
};
static_assert(sizeof(Gradient)==16 && sizeof(Node)==48 && sizeof(Column)==16);
static_assert(offsetof(Column,exact_height_floor)==4 && offsetof(Column,biome)==8);

// A deliberately wider guard than binary32 roundoff. The GPU MUST emit the
// explicit CPU-fallback marker near every decision boundary. This is a
// compatibility policy, not a mathematical proof of parity for arbitrary
// floating-point hardware; positive GPU-only certificates need a CPU oracle.
inline constexpr float threshold_guard=0.008f;
inline constexpr float depth_guard=0.03125f;
inline constexpr int32_t max_world_coordinate=32768;
inline bool safeOrigin(int32_t chunk_x,int32_t chunk_z) noexcept {
    const int64_t x=int64_t(chunk_x)*32,z=int64_t(chunk_z)*32;
    return x>=-max_world_coordinate && z>=-max_world_coordinate &&
           x+31<=max_world_coordinate && z+31<=max_world_coordinate;
}
inline bool uncertain(float value,float threshold) noexcept {
    return !std::isfinite(value) || std::abs(value-threshold)<=threshold_guard;
}
inline bool uncertainDepth(float value,float threshold) noexcept {
    return !std::isfinite(value) || std::abs(value-threshold)<=depth_guard;
}
struct ReconcileResult { bool valid=false; size_t changed=0; };
inline ReconcileResult reconcile(std::span<uint32_t> gpu,
                                 std::span<const uint32_t> reference) noexcept {
    if(gpu.size()!=Gpu_Base_Region::voxels/2 || reference.size()!=gpu.size())return {};
    // Validate the entire reference before writing a single byte.
    for(uint32_t w:reference)
        if(uint16_t(w)==Gpu_Base_Region::fallback ||
           uint16_t(w>>16u)==Gpu_Base_Region::fallback)return {};
    size_t changed=0;
    for(size_t i=0;i<gpu.size();++i)if(gpu[i]!=reference[i]){
        gpu[i]=reference[i];++changed;
    }
    return {true,changed};
}
inline bool encode(const Gpu_Noise_Tables& src,
    std::array<Gradient,2048>& gradients,std::vector<Node>& nodes) {
    if(src.nodes.empty())return false;
    for(size_t i=0;i<gradients.size();++i){
        const double x=src.gradients[i*4],y=src.gradients[i*4+1],z=src.gradients[i*4+2];
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z))return false;
        gradients[i]={float(x),float(y),float(z),0.f};
    }
    nodes.clear();nodes.reserve(src.nodes.size());
    for(const auto& n:src.nodes){
        for(double d:n.delta)if(!std::isfinite(d))return false;
        Node out{};
        out.dx=float(n.delta[0]);out.dy=float(n.delta[1]);
        out.dz=float(n.delta[2]);out.dw=0.f;
        for(size_t j=0;j<4;++j){out.offsets[j]=n.offsets[j];out.next[j]=n.next[j];}
        nodes.push_back(out);
    }
    return true;
}
inline bool encode(const std::array<Gpu_Material_Column,1024>& src,
                   std::array<Column,1024>& dst) noexcept {
    for(size_t i=0;i<src.size();++i){
        const double h=src[i].surface_height;
        if(!std::isfinite(h)||h<-1000000.0||h>1000000.0)return false;
        const double exact=std::floor(h);
        dst[i]={float(h),int32_t(exact),src[i].biome,src[i].padding};
    }
    return true;
}
}
