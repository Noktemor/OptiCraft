#pragma once
#include "world/generation/RidgeNoise.hpp"
#include "world/generation/Gpu_Climate_Data.h"
#include <glm/glm.hpp>
#include <span>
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
#define sampleField sampleFieldUncached
#include "shared/Climate_FP32.inl"
#undef sampleField
    float sampleField(int field,float x,float z) {
        if(!ridge_noise_)return sampleFieldUncached(field,x,z);
        // Adjacent climate queries generally land in the same gradient cell at a given octave.
        // Cache its four immutable corners, not interpolated terrain values or an approximation.
        using R=oc::noise::RidgeNoise;
        struct Cell {uint32_t seed;int i,j;bool valid;R::Grad g[4];};
        static thread_local Cell cache[8][5]{};
        const uint32_t seed=(uint32_t(permutation[field*2048])|(uint32_t(permutation[field*2048+1])<<11u))
            ^ (uint32_t(field)*0xb4b82e39u);
        float frequency=frequencies[field],amp=1.f,sum=0.f,weight=0.f;
        for(int oct=0;oct<octaves[field];++oct){
            const float xx=x*frequency,zz=z*frequency;
            const float a=.8f*xx-.6f*zz,b=.6f*xx+.8f*zz;
            const int i=R::floor_i(a),j=R::floor_i(b);
            auto& cell=cache[field][oct];
            if(!cell.valid || cell.seed!=seed || cell.i!=i || cell.j!=j){
                cell.valid=true;cell.seed=seed;cell.i=i;cell.j=j;
                const uint32_t p=uint32_t(i)*0x9e3779b1u,q=uint32_t(j)*0x85ebca77u;
                const uint32_t p1=p+0x9e3779b1u,q1=q+0x85ebca77u;
                cell.g[0]=R::gradients2[R::mix(p^q^seed)>>29];cell.g[1]=R::gradients2[R::mix(p1^q^seed)>>29];
                cell.g[2]=R::gradients2[R::mix(p^q1^seed)>>29];cell.g[3]=R::gradients2[R::mix(p1^q1^seed)>>29];
            }
            const float dx=a-float(i),dz=b-float(j),u=R::fade(dx),v=R::fade(dz);
            const auto dot=[&](int k,float xx,float zz){return cell.g[k].x*xx+cell.g[k].z*zz;};
            const float n=1.94f*R::blend(R::blend(dot(0,dx,dz),dot(1,dx-1.f,dz),u),
                R::blend(dot(2,dx,dz-1.f),dot(3,dx-1.f,dz-1.f),u),v);
            sum+=n*amp;weight+=amp;frequency*=2.f;amp*=.5f;
        }
        return sum/weight;
    }
#include "shared/Terrain_FP32.inl"
#undef WG_INT8
#undef WG_FLOAT8
#undef WG_FLOAT9
#undef precise
    bool ridgeHeightRow(int x,int z,int stride,int low,int high,std::span<double> out);
    bool ridgeHeightRowInt(int x,int z,int stride,int low,int high,std::span<int32_t> out);
    bool ridgeHeightColumn(int x,int z,int stride,int low,int high,std::span<double> out);
    struct BiomeClimate {float temperature,humidity,weirdness;};
    bool ridgeBiomeRow(int x,int z,std::span<BiomeClimate,32> out);
    int height(int x,int z,int low,int high){
        Raw r{};for(int f=0;f<8;++f)r.value[f]=sampleField(f,float(x),float(z));
        return int(std::floor(heightAt(r,low,high)));
    }
};
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
