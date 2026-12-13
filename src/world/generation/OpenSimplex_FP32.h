#pragma once
#include "world/generation/RidgeNoise.hpp"
#include "world/generation/Ore_Heights_Ridge.h"
#include "world/generation/Gpu_Fp32_Material.h"
#include <glm/glm.hpp>
#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#define OC_WORLDGEN_AVX2 1
#endif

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
    bool ridge_noise_=false;
    std::array<glm::vec4,2048> gradients{};
    std::vector<LatticeNode> nodes;
    std::array<int32_t,8> starts{};
#ifdef OC_WORLDGEN_AVX2
    // One compact descriptor per CPU lattice node; shader tables stay intact.
    std::vector<int32_t> simd_node;
    std::array<std::array<float,2048>,3> grad_f{};
    bool avx2_=false;

    // У intrinsics должны остаться флаги ISA единицы трансляции:
    // GCC не встраивает их при target("no-fma") поверх -march с FMA.
    // Контракцию вычислений, а не поддержку инструкции отключает pragma выше.
    __attribute__((target("avx2"))) void four_veins(int x,int y,int z,float* out)const {
        const __m128 freq=_mm_setr_ps(.11f,.13f,.13f,.13f);
        const auto px=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(float(x)),freq),_mm_setr_ps(0,31.7f,43.1f,-17.3f));
        const auto py=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(float(y)),freq),_mm_setr_ps(0,-4.2f,-12.3f,12.6f));
        const auto pz=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(float(z)),freq),_mm_setr_ps(0,9.9f,7.4f,5.1f));
        const auto xz=_mm_add_ps(px,pz);
        const auto s2=_mm_mul_ps(xz,_mm_set1_ps(-0.211324865405187f));
        const auto yy=_mm_mul_ps(py,_mm_set1_ps(.577350269189626f));
        auto rx=_mm_sub_ps(_mm_add_ps(px,s2),yy);
        auto ry=_mm_add_ps(_mm_mul_ps(xz,_mm_set1_ps(.577350269189626f)),yy);
        auto rz=_mm_sub_ps(_mm_add_ps(pz,s2),yy);
        const auto fx=_mm_floor_ps(rx),fy=_mm_floor_ps(ry),fz=_mm_floor_ps(rz);
        const auto ix=_mm_cvttps_epi32(fx),iy=_mm_cvttps_epi32(fy),iz=_mm_cvttps_epi32(fz);
        rx=_mm_sub_ps(rx,fx);ry=_mm_sub_ps(ry,fy);rz=_mm_sub_ps(rz,fz);
        const auto half=_mm_set1_ps(.5f);
        const auto oct=_mm_or_si128(_mm_cvttps_epi32(_mm_add_ps(rx,half)),
            _mm_or_si128(_mm_slli_epi32(_mm_cvttps_epi32(_mm_add_ps(ry,half)),1),
                         _mm_slli_epi32(_mm_cvttps_epi32(_mm_add_ps(rz,half)),2)));
        auto at=_mm_i32gather_epi32(starts.data(),oct,4);
        auto value=_mm_setzero_ps();
        const auto zero=_mm_setzero_ps();
        const auto negative=_mm_set1_epi32(-1),mask=_mm_set1_epi32(2047);
        for(int i=0;i<24;++i){
            const auto active=_mm_cmpgt_epi32(at,negative);
            if(!_mm_movemask_ps(_mm_castsi128_ps(active)))break;
            const auto j=_mm_and_si128(at,active);
            const auto descriptor=_mm_i32gather_epi32(simd_node.data(),j,4);
            const auto xlo=_mm_and_si128(descriptor,_mm_set1_epi32(3));
            const auto ylo=_mm_and_si128(_mm_srli_epi32(descriptor,2),_mm_set1_epi32(3));
            const auto zlo=_mm_and_si128(_mm_srli_epi32(descriptor,4),_mm_set1_epi32(3));
            const auto second=_mm_and_si128(_mm_srli_epi32(descriptor,6),_mm_set1_epi32(1));
            const auto half_lattice=_mm_mul_ps(_mm_cvtepi32_ps(second),half);
            const auto dx=_mm_add_ps(rx,_mm_sub_ps(half_lattice,_mm_cvtepi32_ps(xlo)));
            const auto dy=_mm_add_ps(ry,_mm_sub_ps(half_lattice,_mm_cvtepi32_ps(ylo)));
            const auto dz=_mm_add_ps(rz,_mm_sub_ps(half_lattice,_mm_cvtepi32_ps(zlo)));
            auto t=_mm_sub_ps(_mm_sub_ps(_mm_sub_ps(_mm_set1_ps(.75f),_mm_mul_ps(dx,dx)),_mm_mul_ps(dy,dy)),_mm_mul_ps(dz,dz));
            const auto pass=_mm_cmpge_ps(t,zero);
            const auto yes=_mm_castps_si128(pass);
            const auto contrib=_mm_and_ps(pass,_mm_castsi128_ps(active));
            if(_mm_movemask_ps(contrib)){
                const auto offset=_mm_slli_epi32(second,10);
                const auto xx=_mm_and_si128(mask,_mm_add_epi32(ix,_mm_or_si128(offset,xlo)));
                const auto y2=_mm_and_si128(mask,_mm_add_epi32(iy,_mm_or_si128(offset,ylo)));
                const auto zz=_mm_and_si128(mask,_mm_add_epi32(iz,_mm_or_si128(offset,zlo)));
                const auto first=_mm_xor_si128(_mm_i32gather_epi32(permutation.data(),xx,4),y2);
                const auto g=_mm_xor_si128(_mm_i32gather_epi32(permutation.data(),first,4),zz);
                const auto a=_mm_mul_ps(dx,_mm_i32gather_ps(grad_f[0].data(),g,4));
                const auto b=_mm_mul_ps(dy,_mm_i32gather_ps(grad_f[1].data(),g,4));
                const auto c=_mm_mul_ps(dz,_mm_i32gather_ps(grad_f[2].data(),g,4));
                const auto dot=_mm_add_ps(_mm_add_ps(a,b),c);
                t=_mm_mul_ps(t,t);
                value=_mm_add_ps(value,_mm_and_ps(contrib,_mm_mul_ps(_mm_mul_ps(t,t),dot)));
            }
            const auto fail=_mm_and_si128(_mm_srli_epi32(descriptor,7),_mm_set1_epi32(255));
            const auto success=_mm_srli_epi32(descriptor,15);
            // Next indices are stored plus one (zero represents the terminal node).
            const auto next=_mm_blendv_epi8(fail,success,yes);
            at=_mm_sub_epi32(_mm_and_si128(next,active),_mm_set1_epi32(1));
        }
        _mm_storeu_ps(out,_mm_min_ps(_mm_set1_ps(1.f),_mm_max_ps(zero,_mm_add_ps(_mm_mul_ps(value,half),half))));
    }
    __attribute__((target("avx2"))) void eight_veins(int x,int y,int z,float* out)const {
        const __m256 freq=_mm256_setr_ps(.11f,.13f,.13f,.13f,.11f,.13f,.13f,.13f);
        const auto px=_mm256_add_ps(_mm256_mul_ps(_mm256_setr_ps(float(x),float(x),float(x),float(x),float(x+1),float(x+1),float(x+1),float(x+1)),freq),_mm256_setr_ps(0,31.7f,43.1f,-17.3f,0,31.7f,43.1f,-17.3f));
        const auto py=_mm256_add_ps(_mm256_mul_ps(_mm256_set1_ps(float(y)),freq),_mm256_setr_ps(0,-4.2f,-12.3f,12.6f,0,-4.2f,-12.3f,12.6f));
        const auto pz=_mm256_add_ps(_mm256_mul_ps(_mm256_set1_ps(float(z)),freq),_mm256_setr_ps(0,9.9f,7.4f,5.1f,0,9.9f,7.4f,5.1f));
        const auto xz=_mm256_add_ps(px,pz);
        const auto s2=_mm256_mul_ps(xz,_mm256_set1_ps(-0.211324865405187f));
        const auto yy=_mm256_mul_ps(py,_mm256_set1_ps(.577350269189626f));
        auto rx=_mm256_sub_ps(_mm256_add_ps(px,s2),yy);
        auto ry=_mm256_add_ps(_mm256_mul_ps(xz,_mm256_set1_ps(.577350269189626f)),yy);
        auto rz=_mm256_sub_ps(_mm256_add_ps(pz,s2),yy);
        const auto fx=_mm256_floor_ps(rx),fy=_mm256_floor_ps(ry),fz=_mm256_floor_ps(rz);
        const auto ix=_mm256_cvttps_epi32(fx),iy=_mm256_cvttps_epi32(fy),iz=_mm256_cvttps_epi32(fz);
        rx=_mm256_sub_ps(rx,fx);ry=_mm256_sub_ps(ry,fy);rz=_mm256_sub_ps(rz,fz);
        const auto half=_mm256_set1_ps(.5f);
        const auto oct=_mm256_or_si256(_mm256_cvttps_epi32(_mm256_add_ps(rx,half)),
            _mm256_or_si256(_mm256_slli_epi32(_mm256_cvttps_epi32(_mm256_add_ps(ry,half)),1),
                         _mm256_slli_epi32(_mm256_cvttps_epi32(_mm256_add_ps(rz,half)),2)));
        auto at=_mm256_i32gather_epi32(starts.data(),oct,4);
        auto value=_mm256_setzero_ps();
        const auto zero=_mm256_setzero_ps();
        const auto negative=_mm256_set1_epi32(-1),mask=_mm256_set1_epi32(2047);
        for(int i=0;i<24;++i){
            const auto active=_mm256_cmpgt_epi32(at,negative);
            if(!_mm256_movemask_ps(_mm256_castsi256_ps(active)))break;
            const auto j=_mm256_and_si256(at,active);
            const auto descriptor=_mm256_i32gather_epi32(simd_node.data(),j,4);
            const auto xlo=_mm256_and_si256(descriptor,_mm256_set1_epi32(3));
            const auto ylo=_mm256_and_si256(_mm256_srli_epi32(descriptor,2),_mm256_set1_epi32(3));
            const auto zlo=_mm256_and_si256(_mm256_srli_epi32(descriptor,4),_mm256_set1_epi32(3));
            const auto second=_mm256_and_si256(_mm256_srli_epi32(descriptor,6),_mm256_set1_epi32(1));
            const auto half_lattice=_mm256_mul_ps(_mm256_cvtepi32_ps(second),half);
            const auto dx=_mm256_add_ps(rx,_mm256_sub_ps(half_lattice,_mm256_cvtepi32_ps(xlo)));
            const auto dy=_mm256_add_ps(ry,_mm256_sub_ps(half_lattice,_mm256_cvtepi32_ps(ylo)));
            const auto dz=_mm256_add_ps(rz,_mm256_sub_ps(half_lattice,_mm256_cvtepi32_ps(zlo)));
            auto t=_mm256_sub_ps(_mm256_sub_ps(_mm256_sub_ps(_mm256_set1_ps(.75f),_mm256_mul_ps(dx,dx)),_mm256_mul_ps(dy,dy)),_mm256_mul_ps(dz,dz));
            const auto pass=_mm256_cmp_ps(t,zero,_CMP_GE_OQ);
            const auto yes=_mm256_castps_si256(pass);
            const auto contrib=_mm256_and_ps(pass,_mm256_castsi256_ps(active));
            if(_mm256_movemask_ps(contrib)){
                const auto offset=_mm256_slli_epi32(second,10);
                const auto xx=_mm256_and_si256(mask,_mm256_add_epi32(ix,_mm256_or_si256(offset,xlo)));
                const auto y2=_mm256_and_si256(mask,_mm256_add_epi32(iy,_mm256_or_si256(offset,ylo)));
                const auto zz=_mm256_and_si256(mask,_mm256_add_epi32(iz,_mm256_or_si256(offset,zlo)));
                const auto first=_mm256_xor_si256(_mm256_i32gather_epi32(permutation.data(),xx,4),y2);
                const auto g=_mm256_xor_si256(_mm256_i32gather_epi32(permutation.data(),first,4),zz);
                const auto a=_mm256_mul_ps(dx,_mm256_i32gather_ps(grad_f[0].data(),g,4));
                const auto b=_mm256_mul_ps(dy,_mm256_i32gather_ps(grad_f[1].data(),g,4));
                const auto c=_mm256_mul_ps(dz,_mm256_i32gather_ps(grad_f[2].data(),g,4));
                const auto dot=_mm256_add_ps(_mm256_add_ps(a,b),c);
                t=_mm256_mul_ps(t,t);
                value=_mm256_add_ps(value,_mm256_and_ps(contrib,_mm256_mul_ps(_mm256_mul_ps(t,t),dot)));
            }
            const auto fail=_mm256_and_si256(_mm256_srli_epi32(descriptor,7),_mm256_set1_epi32(255));
            const auto success=_mm256_srli_epi32(descriptor,15);
            // Next indices are stored plus one (zero represents the terminal node).
            const auto next=_mm256_blendv_epi8(fail,success,yes);
            at=_mm256_sub_epi32(_mm256_and_si256(next,active),_mm256_set1_epi32(1));
        }
        _mm256_storeu_ps(out,_mm256_min_ps(_mm256_set1_ps(1.f),_mm256_max_ps(zero,_mm256_add_ps(_mm256_mul_ps(value,half),half))));
    }
#endif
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
#ifdef OC_WORLDGEN_AVX2
        avx2_=__builtin_cpu_supports("avx2");
        simd_node.clear();
        if(avx2_){
            simd_node.reserve(n.size());
            for(const auto& v:n){
                const int lattice=v.offsets[0]>=1024?1024:0;
                const int64_t x=int64_t(v.offsets[0])-lattice;
                const int64_t y=int64_t(v.offsets[1])-lattice;
                const int64_t z=int64_t(v.offsets[2])-lattice;
                const float half_lattice=lattice ? .5f : 0.f;
                // Два смежных кубических слоя. В каждом из них смещения
                // градиента и координаты узла связаны точно, без округления.
                // Нестандартную таблицу обрабатывает общий скалярный путь.
                if(x<0||x>3||y<0||y>3||z<0||z>3||
                    v.dx!=half_lattice-float(x)||v.dy!=half_lattice-float(y)||
                    v.dz!=half_lattice-float(z)||
                    v.next[0]<-1||v.next[0]>254||v.next[1]<-1||v.next[1]>254){
                    avx2_=false;
                    simd_node.clear();
                    break;
                }
                // xyz: 2 бита на ось, слой: 1 бит, два перехода: по 8 бит.
                simd_node.push_back(int32_t(x|(y<<2)|(z<<4)|((lattice!=0)<<6)|
                                   ((v.next[0]+1)<<7)|((v.next[1]+1)<<15)));
            }
            if(avx2_)for(size_t i=0;i<g.size();++i){grad_f[0][i]=g[i].x;grad_f[1][i]=g[i].y;grad_f[2][i]=g[i].z;}
        }
#endif
        return true;
    }
    void useRidgeNoise(bool enabled) noexcept {ridge_noise_=enabled;}
    bool canPairMaterials() const noexcept {
        if(ridge_noise_)return false;
#ifdef OC_WORLDGEN_AVX2
        return avx2_;
#else
        return false;
#endif
    }
    static uint32_t classified_veins(const float* v,int depth,uint32_t biome,
                                   const std::array<uint32_t,10>& ids) {
        if(depth>=90){
            if(v[0]>.915f)return ids[3];
            if(v[0]>.86f)return ids[4];
            if(v[1]>.86f)return ids[5];
            if(v[2]>.88f)return ids[6];
            if(v[3]>.80f)return ids[7];
            return v[0]>.74f?ids[8]:ids[0];
        }
        if(v[1]>.86f)return ids[5];
        if(v[3]>.80f)return ids[7];
        if(v[2]>.92f)return ids[6];
        return v[0]>.82f?ids[8]:((v[0]>.70f&&biome==4u)?ids[9]:ids[0]);
    }
    uint32_t ridgeMaterialCpu(int x,int y,int z,int depth,uint32_t biome,
                              const std::array<uint32_t,10>& ids)const {
        const auto seed=uint32_t(permutation[0])|(uint32_t(permutation[1])<<11u);
        const oc::noise::RidgeNoise noise{seed^0x1d116e29u};
        const auto vein=[&](float frequency,float ox,float oy,float oz){
            return noise.noise3(float(x)*frequency+ox,float(y)*frequency+oy,float(z)*frequency+oz)*0.5f+0.5f;
        };
        // Same order and calibrated marginal thresholds as the Ridge prototype.
        // Don't call the shared OpenSimplex dispatcher for every ore field.
        const auto ore=[&]{return vein(0.11f,0.f,0.f,0.f);};
        if(depth>=250){
            const float v=ore();return v>0.85675f?ids[2]:(v>0.75685f?ids[3]:ids[1]);
        }
        if(depth>=90){
            const float v=ore();
            if(v>0.9566f)return ids[3];
            if(v>0.88315f)return ids[4];
            if(vein(0.13f,31.7f,-4.2f,9.9f)>0.88315f)return ids[5];
            if(vein(0.13f,43.1f,-12.3f,7.4f)>0.9091f)return ids[6];
            if(vein(0.13f,-17.3f,12.6f,5.1f)>0.80695f)return ids[7];
            return v>0.7326f?ids[8]:ids[0];
        }
        if(vein(0.13f,31.7f,-4.2f,9.9f)>0.88315f)return ids[5];
        if(vein(0.13f,-17.3f,12.6f,5.1f)>0.80695f)return ids[7];
        if(vein(0.13f,43.1f,-12.3f,7.4f)>0.96405f)return ids[6];
        const float v=ore();
        return v>0.83135f?ids[8]:((v>0.68855f && biome==4u)?ids[9]:ids[0]);
    }
    uint32_t layeredRidgeMaterialCpu(int x,int y,int z,int depth,bool badlands,bool forest,
                                     const std::array<uint32_t,10>& ids)const {
        const auto stone=ids[depth>=250?1:0];
        if(y<Config::world_min_y || y>Config::world_max_y)return stone;
        const auto& bands=Ridge_Ore_Heights::profiles[std::size_t(y-Config::world_min_y)];
        const auto seed=uint32_t(permutation[0])|(uint32_t(permutation[1])<<11u);
        const oc::noise::RidgeNoise noise{seed^0x1d116e29u};
        const auto content=[&](float frequency,float dx,float dy,float dz){
            return noise.noise3(float(x)*frequency+dx,float(y)*frequency+dy,float(z)*frequency+dz)*0.5f+0.5f;
        };
        const float gold=badlands?bands.badlands_gold:bands.gold;
        const bool mossy=forest && depth<90;
        // Main field is shared by iron, precious ores and mossy stone.
        // Different veins remain spatially coherent at all chunk borders.
        const bool need_core=bands.iron<2.f || gold<2.f || bands.diamond<2.f || bands.rare<2.f || mossy;
        const float core=need_core ? content(0.11f,0.f,0.f,0.f) : 0.5f;
        if(core>bands.rare)return ids[2];
        if(core>bands.diamond)return ids[3];
        // Use the opposite tail so overlapping diamond and gold bands do not
        // erase gold. It costs no extra noise sample.
        if(1.f-core>gold)return ids[4];
        if(bands.copper<2.f && content(0.13f,31.7f,-4.2f,9.9f)>bands.copper)return ids[5];
        if(bands.lapis<2.f && content(0.13f,43.1f,-12.3f,7.4f)>bands.lapis)return ids[6];
        if(bands.coal<2.f && content(0.13f,-17.3f,12.6f,5.1f)>bands.coal)return ids[7];
        if(core>bands.iron)return ids[8];
        return mossy && core>0.68855f ? ids[9] : stone;
    }
    uint32_t materialCpu(int x,int y,int z,int depth,uint32_t biome,const std::array<uint32_t,10>& ids)const {
        if(ridge_noise_)return ridgeMaterialCpu(x,y,z,depth,biome,ids);
#ifdef OC_WORLDGEN_AVX2
        if(avx2_ && depth<250){
            float v[4];four_veins(x,y,z,v);
            return classified_veins(v,depth,biome,ids);
        }
#endif
        return sharedMaterial(x,y,z,depth,biome,ids);
    }
    std::array<uint32_t,2> materialCpuPair(int x,int y,int z,int d0,int d1,uint32_t b0,uint32_t b1,
                                          const std::array<uint32_t,10>& ids)const {
#ifdef OC_WORLDGEN_AVX2
        if(!ridge_noise_ && avx2_ && d0<250 && d1<250){
            float v[8];eight_veins(x,y,z,v);
            return {classified_veins(v,d0,b0,ids),classified_veins(v+4,d1,b1,ids)};
        }
#endif
        return {materialCpu(x,y,z,d0,b0,ids),materialCpu(x+1,y,z,d1,b1,ids)};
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
#undef OC_WORLDGEN_AVX2
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
