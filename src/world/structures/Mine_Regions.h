#ifndef OPTICRAFT_MINE_REGIONS_H
#define OPTICRAFT_MINE_REGIONS_H

#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

// A second deterministic family of regional structures. The footprint remains
// strictly inside its region, including on the negative side of world zero.
namespace Mine_Regions {
inline constexpr int cell_size=384;
inline constexpr int inset=96;
inline constexpr int half_extent=64;
inline constexpr int reach=68;
inline constexpr int footprint=129;
inline int floor_div(int x,int divisor){ return Dungeon_Regions::floor_div(x,divisor); }
inline uint64_t hash(uint32_t seed,int cx,int cz,uint64_t salt){
    return Dungeon_Regions::region_hash(seed,cx,cz,salt);
}
struct Site { int x=0,y=0,z=0;uint32_t layout_seed=0; };
inline bool candidate(uint32_t seed,int cx,int cz){
    return hash(seed,cx,cz,0x4d494e4501ull)%100u<34u;
}
inline bool valid_region(int cx,int cz){
    const int64_t x=int64_t(cx)*cell_size,z=int64_t(cz)*cell_size;
    return x>int64_t(INT32_MIN)+1024 && z>int64_t(INT32_MIN)+1024 &&
           x<int64_t(INT32_MAX)-1024 && z<int64_t(INT32_MAX)-1024;
}
inline std::pair<int,int> centre(uint32_t seed,int cx,int cz){
    constexpr int span=cell_size-2*inset;
    const int64_t x=int64_t(cx)*cell_size+inset+int(hash(seed,cx,cz,0x4d494e4502ull)%span);
    const int64_t z=int64_t(cz)*cell_size+inset+int(hash(seed,cx,cz,0x4d494e4503ull)%span);
    return {int(x),int(z)};
}
inline std::optional<Site> site(uint32_t seed,int cx,int cz,int surface,int sea_level){
    if(!valid_region(cx,cz)||!candidate(seed,cx,cz) || surface<=sea_level+6 || surface>=350)return std::nullopt;
    const auto [x,z]=centre(seed,cx,cz);
    const int depth=49+int(hash(seed,cx,cz,0x4d494e4504ull)%17u);
    const int y=std::clamp(surface-depth,12,105);
    return Site{x-half_extent,y,z-half_extent,uint32_t(hash(seed,cx,cz,0x4d494e4505ull))};
}
}
#endif
