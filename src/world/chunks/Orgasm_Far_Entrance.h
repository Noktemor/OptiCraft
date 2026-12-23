#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <stop_token>
#include <vector>

namespace Chunk_Residency {
struct Far_Entrance_Cut {uint16_t local=0;int16_t top=0,floor=0;};
struct Far_Entrance_Tile {
    int x=0,z=0;uint16_t material=0;
    std::vector<Far_Entrance_Cut> cuts;
    // Each column is covered at most once and sorted in row-major order.
    const Far_Entrance_Cut* find(int x,int z)const noexcept{
        if(x<0||x>=32||z<0||z>=32)return nullptr;
        const uint16_t at=uint16_t(z*32+x);
        auto it=std::lower_bound(cuts.begin(),cuts.end(),at,[](const auto& a,uint16_t b){return a.local<b;});
        return it!=cuts.end()&&it->local==at?&*it:nullptr;
    }
};
} // namespace Chunk_Residency
