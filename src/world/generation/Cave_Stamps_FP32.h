#pragma once
#include "world/generation/OpenSimplex_FP32.h"
#include "world/generation/Gpu_Cave_Data.h"
#include <stdexcept>
#include <functional>
#include <cstdlib>
#include <optional>
#include <cassert>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-fast-math", "fp-contract=off")
#endif
namespace Worldgen_FP32 {
using glm::min;using glm::max;
class CaveStamps {
    std::optional<Kernel> noise_;
    std::span<const int32_t> heights_;
    bool clip_field_=false;
    bool partial_clip_=false;
    int targetX_=0,targetZ_=0,targetSize_=0;
    int regionX_,regionZ_,chunkX_,chunkZ_,clipSize_=32;
    std::function<int(int,int)> heightFunction_;
    float caveNoise(float x,float y,float z){assert(noise_);return noise_->open_simplex3({x,y,z});}
    int caveHeight(int x,int z){
        int lx=x-(regionX_-320),lz=z-(regionZ_-320);
        if(lx<0||lz<0||lx>=896||lz>=896)throw std::out_of_range("Cave height atlas");
        return heightFunction_?heightFunction_(x,z):heights_[lz*896+lx];
    }
    bool caveReachable(float x,float z,float radius){return x+radius>=float(chunkX_) && x-radius<=float(chunkX_+clipSize_-1) && z+radius>=float(chunkZ_) && z-radius<=float(chunkZ_+clipSize_-1);}
    // The original regional reach check stays in force. For demand-local V8
    // only, reject a walker whose whole remaining path cannot touch the tile.
    // At the guarded coordinates each axis advances by <1.125 per step,
    // including FP32 rounding. A chain of child lives max(10, remaining/2)
    // can extend beyond the parent's stop by at most 10 steps, and the
    // largest chamber is 12.5. The wider 1.25*life+40 keeps all valid stamps.
    bool couldReachDemand(float x,float z,int life) const noexcept {
        const float reach=float(life)*1.25f+40.f;
        return !partial_clip_ || (x+reach>=float(targetX_) && x-reach<=float(targetX_+targetSize_-1) &&
                                 z+reach>=float(targetZ_) && z-reach<=float(targetZ_+targetSize_-1));
    }
    bool couldEmitRadius(float x,float z) const noexcept {
        // Each Ridge gradient dot is bounded by 3 and trilinear blending
        // cannot exceed that range, barring a few binary32 ulps. With 1.32
        // scale and an original 4.4 block maximum, the stamp radius is < 6.5.
        // Ten blocks covers that radius, the floor/ceil clip and FP32 slack.
        constexpr float R=10.f;
        if(partial_clip_ && (x+R<float(targetX_) || x-R>float(targetX_+targetSize_-1) ||
                             z+R<float(targetZ_) || z-R>float(targetZ_+targetSize_-1)))return false;
        return !clip_field_ || (x+R>=float(chunkX_) && x-R<=float(chunkX_+clipSize_-1) &&
                                 z+R>=float(chunkZ_) && z-R<=float(chunkZ_+clipSize_-1));
    }
    void caveFailure(){throw std::runtime_error("Cave worm capacity");}
    void caveEmit(float x,float y,float z,float rxz,float ry,uint type){
        float radius=rxz*(type>=2u?1.10f:1.0f);
        if(int(std::floor(x-radius))>chunkX_+clipSize_-1||int(std::ceil(x+radius))<chunkX_||int(std::floor(z-radius))>chunkZ_+clipSize_-1||int(std::ceil(z+radius))<chunkZ_)return;
        if(partial_clip_ && (int(std::floor(x-radius))>targetX_+targetSize_-1||int(std::ceil(x+radius))<targetX_||
                             int(std::floor(z-radius))>targetZ_+targetSize_-1||int(std::ceil(z+radius))<targetZ_))return;
        stamps.push_back({x,y,z,rxz,ry,type,0,0});
    }
    static void multiply(uint a,uint b,uint& hi,uint& lo){uint64_t v=uint64_t(a)*b;hi=uint(v>>32);lo=uint(v);}
public:
    std::vector<Gpu_Cave_Dispatch::Stamp> stamps;
    void useRidgeNoise(bool enabled) noexcept {if(noise_)noise_->useRidgeNoise(enabled);}
    void clipUnusedRadiusField(bool enabled) noexcept {
        static const bool try_clip=[]{const char* v=std::getenv("OPTICRAFT_WORLDGEN_CLIP_CAVE_FIELD");return !v||v[0]!='0';}();
        clip_field_=enabled && try_clip && regionX_>=-1000000 && regionX_<=1000000 &&
                                         regionZ_>=-1000000 && regionZ_<=1000000;
    }
    void clipDemandTile(int x,int z,int side) noexcept {
        partial_clip_=true; targetX_=x; targetZ_=z; targetSize_=side;
    }
    CaveStamps(const Gpu_Noise_Tables& tables,std::span<const int32_t> heights,int rx,int rz,int cx,int cz)
        :heights_(heights),regionX_(rx),regionZ_(rz),chunkX_(cx),chunkZ_(cz){
        if(heights.size()!=896u*896u)throw std::invalid_argument("Cave inputs");
        noise_.emplace();if(!noise_->initialize(tables))throw std::invalid_argument("Cave inputs");
    }
    CaveStamps(const Gpu_Noise_Tables& tables,std::function<int(int,int)> height,int rx,int rz,int width)
        :regionX_(rx),regionZ_(rz),chunkX_(rx),chunkZ_(rz),clipSize_(width),heightFunction_(std::move(height)){
        noise_.emplace();if(!noise_->initialize(tables))throw std::invalid_argument("Cave noise tables");
    }
    // The sealed and giant stamps use only their own integer RNG and the
    // shared FP32 trig. No material/noise lattice or height atlas is used.
    struct SealedOnly{};
    CaveStamps(SealedOnly,int rx,int rz,int width)noexcept
        :regionX_(rx),regionZ_(rz),chunkX_(rx),chunkZ_(rz),clipSize_(width){}
#define precise
#define WG_INOUT(T) T&
#define WG_UMUL(a,b,hi,lo) multiply(a,b,hi,lo)
#include "shared/Cave_Stamps_FP32.inl"
#undef WG_INOUT
#undef WG_UMUL
#undef precise
    void generate(uint seed){
        if(!noise_)throw std::logic_error("Sealed-only cave stamp producer cannot generate worms");
        stamps.clear();
        for(int z=0;z<14;++z)for(int x=0;x<14;++x)caveSpawnCell(regionX_/64-5+x,regionZ_/64-5+z,seed);
        appendSealed(seed);
    }
    void appendSealed(uint seed){
        auto div=[](int x){return x/144-((x<0&&x%144!=0)?1:0);};
        for(int z=div(regionZ_-64);z<=div(regionZ_+320);++z)
            for(int x=div(regionX_-64);x<=div(regionX_+320);++x)caveSpawnSealed(x,z,seed);
        auto giantDiv=[](int x){return x/384-((x<0&&x%384!=0)?1:0);};
        for(int z=giantDiv(regionZ_-384);z<=giantDiv(regionZ_+640);++z)
            for(int x=giantDiv(regionX_-384);x<=giantDiv(regionX_+640);++x)caveSpawnGiant(x,z,seed);
    }
};
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
