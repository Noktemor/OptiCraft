#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <glm/glm.hpp>

namespace Sponge {
inline constexpr int reach=6;
inline constexpr std::size_t capacity=64;
inline constexpr std::array<glm::ivec3,6> neighbors{{
    {0,-1,0},{0,1,0},{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}
}};
struct WaterCells {
    std::array<glm::ivec3,capacity> cells{};
    std::size_t count=0;
};

template<class IsLoadedWater>
WaterCells collect(glm::ivec3 origin,IsLoadedWater&& water){
    constexpr int side=2*reach+1;
    std::bitset<side*side*side> seen;
    seen.set((reach*side+reach)*side+reach); // the sponge itself is not a candidate
    WaterCells out;
    std::array<int,capacity> depth{};
    auto visit=[&](glm::ivec3 p,int d){
        const auto q=p-origin+glm::ivec3(reach);
        const auto i=std::size_t((q.y*side+q.z)*side+q.x);
        if(seen.test(i))return;
        seen.set(i);
        if(water(p)){
            depth[out.count]=d;
            out.cells[out.count++]=p;
        }
    };
    for(const auto& d:neighbors)visit(origin+d,1);
    for(std::size_t i=0;i<out.count && out.count<capacity;++i){
        if(depth[i]>=reach)continue;
        for(const auto& d:neighbors){
            if(out.count==capacity)break;
            visit(out.cells[i]+d,depth[i]+1);
        }
    }
    return out;
}
}
