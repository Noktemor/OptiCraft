#ifndef OPTICRAFT_TEMPLE_REGIONS_H
#define OPTICRAFT_TEMPLE_REGIONS_H

#include "world/structures/Dungeon_Regions.h"
#include <cstdint>
#include <climits>
#include <optional>
#include <utility>

// Independent surface sites, safely contained in their own 512x512 regions.
// The plan never depends on a chunk being loaded or on generator thread order.
namespace Temple_Regions {
inline constexpr int cell_size=512, inset=96, half_extent=24, footprint=49, reach=28;
inline int floor_div(int x,int divisor){return Dungeon_Regions::floor_div(x,divisor);}
inline uint64_t hash(uint32_t seed,int cx,int cz,uint64_t salt){
    return Dungeon_Regions::region_hash(seed,cx,cz,salt);
}
inline bool valid_region(int cx,int cz){
    const int64_t x=int64_t(cx)*cell_size,z=int64_t(cz)*cell_size;
    return x>int64_t(INT32_MIN)+2048 && z>int64_t(INT32_MIN)+2048 &&
           x<int64_t(INT32_MAX)-2048 && z<int64_t(INT32_MAX)-2048;
}
inline bool candidate(uint32_t seed,int cx,int cz){
    return hash(seed,cx,cz,0x54454d504c4501ull)%100u<32u;
}
// Non-overlapping additive stream: never replaces a legacy temple.
inline bool extra_candidate(uint32_t seed,int cx,int cz){
    return !candidate(seed,cx,cz) && hash(seed,cx,cz,0x434c415353494301ull)%100u<49u;
}
// Use only the disjoint, previously empty region stream.
inline constexpr int heathwatch_min_x=8,heathwatch_max_x=40,heathwatch_min_z=9,heathwatch_max_z=43;
inline constexpr int heathwatch_entry_x=24,heathwatch_entry_y=6,heathwatch_entry_z=38;
inline bool heathwatch_candidate(uint32_t seed,int cx,int cz){
    return !candidate(seed,cx,cz)&&!extra_candidate(seed,cx,cz);
}
// Legacy temple regions are never touched. The new plan requires hot
// Desert; the existing extra-landmark plan for that biome is empty, and
// woodland checks are disjoint. Try an existing landmark first anyway.
inline bool dry_cistern_candidate(uint32_t seed,int cx,int cz){
    return !candidate(seed,cx,cz);
}
inline std::pair<int,int> centre(uint32_t seed,int cx,int cz){
    constexpr int span=cell_size-2*inset;
    return {int(int64_t(cx)*cell_size+inset+int(hash(seed,cx,cz,0x54454d504c4502ull)%span)),
            int(int64_t(cz)*cell_size+inset+int(hash(seed,cx,cz,0x54454d504c4503ull)%span))};
}
struct Site {int x=0,y=0,z=0;uint32_t layout_seed=0;bool ruin=false;};
inline std::optional<Site> heathwatch_site(uint32_t seed,int cx,int cz,int surface,int sea_level){
    if(!valid_region(cx,cz)||!heathwatch_candidate(seed,cx,cz)||
       surface<=sea_level+6||surface>=221)return {};
    const auto [x,z]=centre(seed,cx,cz);
    return Site{x-half_extent,surface-5,z-half_extent,uint32_t(hash(seed,cx,cz,0x48454154484c4159ull)),false};
}
inline std::optional<Site> site(uint32_t seed,int cx,int cz,int surface,int sea_level,bool extra=false){
    if(!valid_region(cx,cz)||!(extra?extra_candidate(seed,cx,cz):candidate(seed,cx,cz)) ||
       surface<=sea_level+(extra?0:7) || surface>=235)
        return std::nullopt;
    const auto [x,z]=centre(seed,cx,cz);
    const bool ruin=(hash(seed,cx,cz,0x54454d504c4504ull)&1u)!=0;
    // Local y=5 is the surface floor; y=0..4 is the concealed substructure.
    return Site{x-half_extent,surface-5,z-half_extent,
                uint32_t(hash(seed,cx,cz,0x54454d504c4505ull)),ruin};
}
}
#endif
