#pragma once
#include "world/chunks/Orgasm_Far_Entrance.h"
#include "world/generation/Addressable_Caves.h"
#include <array>
#include <cmath>
#include <limits>
#include <stop_token>
namespace Chunk_Residency {
template<class Height>
std::shared_ptr<const Far_Entrance_Tile> build_far_entrance_tile(int tx,int tz,uint32_t seed,int sea,
        uint16_t material,Height height,std::stop_token stop={}){
    if(stop.stop_requested())return {};
    auto result=std::make_shared<Far_Entrance_Tile>();result->x=tx;result->z=tz;result->material=material;
    constexpr int side=32,maxCut=8;
    const int ox=tx*side,oz=tz*side;
    std::vector<Gpu_Cave_Dispatch::Stamp> stamps;
    Addressable_Caves::append_entrances(stamps,{ox,oz,side},seed,height);
    constexpr int16_t unknown=std::numeric_limits<int16_t>::min();
    std::array<int16_t,side*side> top;top.fill(unknown);
    std::array<uint8_t,side*side> mask{};
    for(const auto& st:stamps){
        if(stop.stop_requested())return {};
        const int x0=std::max(ox,int(std::floor(st.x-st.rxz))),x1=std::min(ox+side-1,int(std::ceil(st.x+st.rxz)));
        const int z0=std::max(oz,int(std::floor(st.z-st.rxz))),z1=std::min(oz+side-1,int(std::ceil(st.z+st.rxz)));
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            const float dx=(float(x)+.5f-st.x)/st.rxz,dz=(float(z)+.5f-st.z)/st.rxz;
            const float dx2=dx*dx,dz2=dz*dz;
            if(dx2+dz2>1.f)continue;
            const uint16_t k=uint16_t((z-oz)*side+x-ox);
            if(top[k]==unknown)top[k]=int16_t(std::clamp(height(x,z),-32767,32767));
            const int h=top[k];
            // Do not infer wet or over-height shafts. The exact generator
            // only permits the open network below its upper bound (130).
            if(h<=sea+maxCut||h>130)continue;
            for(int d=0;d<maxCut;++d){
                const int y=h-d;
                const float dy=(float(y)+.5f-st.y)/st.ry,dy2=dy*dy;
                if(dx2+dy2+dz2<=1.f)mask[k]|=uint8_t(1u<<d);
            }
        }
    }
    for(uint16_t k=0;k<mask.size();++k){
        int depth=0;while(depth<maxCut&&(mask[k]&(1u<<depth)))++depth;
        if(depth)result->cuts.push_back({k,top[k],int16_t(top[k]-depth)});
    }
    return result;
}
} // namespace Chunk_Residency
