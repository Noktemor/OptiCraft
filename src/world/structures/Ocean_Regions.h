#ifndef OPTICRAFT_OCEAN_REGIONS_H
#define OPTICRAFT_OCEAN_REGIONS_H

#include "world/structures/Dungeon_Regions.h"
#include <climits>
#include <cstdint>
#include <optional>
#include <utility>

// Deep-water sites use independent hash cells; no loaded-chunk / thread state.
namespace Ocean_Regions {
inline constexpr int cell_size=576, inset=104, half_extent=24, footprint=49, reach=28;
inline int floor_div(int x,int divisor){return Dungeon_Regions::floor_div(x,divisor);}
inline uint64_t hash(uint32_t seed,int cx,int cz,uint64_t salt){
    return Dungeon_Regions::region_hash(seed,cx,cz,salt);
}
inline bool valid_region(int cx,int cz){
    const int64_t x=int64_t(cx)*cell_size,z=int64_t(cz)*cell_size;
    return x>int64_t(INT32_MIN)+4096 && z>int64_t(INT32_MIN)+4096 &&
           x<int64_t(INT32_MAX)-4096 && z<int64_t(INT32_MAX)-4096;
}
inline bool candidate(uint32_t seed,int cx,int cz){
    return hash(seed,cx,cz,0x4f4345414e0101ull)%100u<38u;
}
inline bool survey_candidate(uint32_t seed,int cx,int cz){
    const auto value=hash(seed,cx,cz,0x4f4345414e0101ull)%100u;
    return value>=38u&&value<68u;
}
inline std::pair<int,int> centre(uint32_t seed,int cx,int cz){
    constexpr int span=cell_size-2*inset;
    return {int(int64_t(cx)*cell_size+inset+int(hash(seed,cx,cz,0x4f4345414e0202ull)%span)),
            int(int64_t(cz)*cell_size+inset+int(hash(seed,cx,cz,0x4f4345414e0303ull)%span))};
}
struct Site{int x=0,y=0,z=0;uint32_t layout_seed=0;bool ruin=false;};
// A private extension of a suitable full site, never an additional candidate.
inline bool salvage_depth(int seabed,int sea_level,int lo,int hi) noexcept {
    return seabed>=sea_level-46&&seabed<=sea_level-21&&hi-lo<=4;
}
inline std::optional<Site> site(uint32_t seed,int cx,int cz,int seabed,int sea_level,bool survey=false){
    // Building roof at local y=21; origin at seabed-4 => >= 1 block below sea.
    // Keep foundations above bedrock, and avoid intertidal / overly deep sites.
    if(!valid_region(cx,cz)||!(survey?survey_candidate(seed,cx,cz):candidate(seed,cx,cz)) ||
       seabed<sea_level-(survey?43:48) || seabed>sea_level-18)return std::nullopt;
    const auto [x,z]=centre(seed,cx,cz);
    return Site{x-half_extent,seabed-4,z-half_extent,
                uint32_t(hash(seed,cx,cz,0x4f4345414e0404ull)),
                (hash(seed,cx,cz,0x4f4345414e0505ull)&1u)!=0};
}
}
#endif
