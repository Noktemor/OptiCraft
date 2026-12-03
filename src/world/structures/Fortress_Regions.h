#ifndef OPTICRAFT_FORTRESS_REGIONS_H
#define OPTICRAFT_FORTRESS_REGIONS_H
#include "world/structures/Dungeon_Regions.h"
#include <climits>
#include <cstdint>
#include <optional>
#include <utility>
namespace Fortress_Regions {
inline constexpr int cell_size=832,inset=144,half_extent=32,reach=36;
inline int floor_div(int x,int d){return Dungeon_Regions::floor_div(x,d);}
inline uint64_t hash(uint32_t seed,int x,int z,uint64_t salt){return Dungeon_Regions::region_hash(seed,x,z,salt);}
inline bool valid_region(int x,int z){const int64_t a=int64_t(x)*cell_size,b=int64_t(z)*cell_size;return a>INT32_MIN+4096&&b>INT32_MIN+4096&&a<INT32_MAX-4096&&b<INT32_MAX-4096;}
inline bool candidate(uint32_t seed,int x,int z){return hash(seed,x,z,0x464f5254520101ull)%100u<48u;}
inline std::pair<int,int> centre(uint32_t seed,int x,int z){constexpr int span=cell_size-2*inset;return {int(int64_t(x)*cell_size+inset+int(hash(seed,x,z,0x464f5254520202ull)%span)),int(int64_t(z)*cell_size+inset+int(hash(seed,x,z,0x464f5254520303ull)%span))};}
struct Site{int x=0,y=0,z=0;uint32_t layout_seed=0;bool ruined=false;};
inline std::optional<Site> site(uint32_t seed,int rx,int rz,int ground,int sea_level){
 if(!valid_region(rx,rz)||!candidate(seed,rx,rz)||ground<sea_level+5||ground>sea_level+105)return std::nullopt;
 const auto [x,z]=centre(seed,rx,rz);
 return Site{x-half_extent,ground-5,z-half_extent,uint32_t(hash(seed,rx,rz,0x464f5254520404ull)),(hash(seed,rx,rz,0x464f5254520505ull)%4u)==0u};
}
}
#endif
