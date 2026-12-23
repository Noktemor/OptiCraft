#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace OptiCraft::Vulkan {
// Far terrain uses axis-aligned faces, a texture scale in eighth-block
// increments and an integral light code. Preserve absolute position and UV
// floats verbatim; encode only the three constrained attributes.
struct FarItemVertex {
    float x,y,z,u,v;
    uint32_t face;
    static uint32_t pack(float nx,float ny,float nz,float light) {
        const std::array<float,3> n{nx,ny,nz};
        int axis=-1;
        for(int k=0;k<3;++k)if(n[k]!=0.f){
            if(axis>=0)throw std::invalid_argument("far vertex normal must be axis-aligned");
            axis=k;
        }
        if(axis<0||!std::isfinite(n[axis])||!std::isfinite(light))
            throw std::invalid_argument("far vertex face");
        const float eighths=std::abs(n[axis])*8.f;
        if(eighths<8.f||eighths>256.f||light<0.f||light>511.f)
            throw std::invalid_argument("far vertex attribute range");
        const auto scale=uint32_t(eighths),l=uint32_t(light);
        if(float(scale)!=eighths||float(l)!=light)
            throw std::invalid_argument("far vertex nonintegral attribute");
        const uint32_t dir=uint32_t(axis*2+(n[axis]<0.f));
        return dir|(scale<<3)|(l<<12);
    }
    static std::array<float,4> unpack(uint32_t face) noexcept {
        std::array<float,4> result{};
        const unsigned d=face&7u;
        if(d<6)result[d/2]=float((face>>3)&511u)*((d&1u)?-.125f:.125f);
        result[3]=float((face>>12)&511u);
        return result;
    }
};
static_assert(sizeof(FarItemVertex)==24);
}
