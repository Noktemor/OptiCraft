#ifndef OPTICRAFT_DUNGEON_REGIONS_H
#define OPTICRAFT_DUNGEON_REGIONS_H
#include <cstdint>
#include <utility>
#include <optional>
#include <algorithm>
#include <limits>

namespace Dungeon_Regions {
inline constexpr int cell_size=256;
inline constexpr int inset=48;
inline constexpr int half_extent=27;
inline constexpr int reach=56;

inline int floor_div(int a,int b){return a>=0?a/b:int(-((-int64_t(a)+b-1)/b));}
inline uint64_t mix(uint64_t x){
    x+=0x9e3779b97f4a7c15ull;x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;
    x=(x^(x>>27))*0x94d049bb133111ebull;return x^(x>>31);
}
inline uint64_t region_hash(uint32_t seed,int cx,int cz,uint64_t salt){
    uint64_t h=mix(uint64_t(seed)^salt);
    h=mix(h^uint64_t(uint32_t(cx)));
    return mix(h^(uint64_t(uint32_t(cz))<<1));
}
struct Site {int x=0,y=0,z=0;uint32_t layout_seed=0;};
// Центр/глубина не зависят от порядка потоков и загрузки чанков.
inline std::optional<Site> site(uint32_t seed,int cx,int cz,int surface,int sea_level){
    if(region_hash(seed,cx,cz,0xD0D07Eull)%100u>=42u)return std::nullopt;
    if(surface<=sea_level+2||surface>=340)return std::nullopt;
    const int64_t base_x=int64_t(cx)*cell_size,base_z=int64_t(cz)*cell_size;
    if(base_x<std::numeric_limits<int>::min()+512 || base_z<std::numeric_limits<int>::min()+512 ||
       base_x>std::numeric_limits<int>::max()-512 || base_z>std::numeric_limits<int>::max()-512)return std::nullopt;
    const int span=cell_size-2*inset;
    const int centre_x=int(base_x)+inset+int(region_hash(seed,cx,cz,0xD0D701ull)%uint64_t(span));
    const int centre_z=int(base_z)+inset+int(region_hash(seed,cx,cz,0xD0D702ull)%uint64_t(span));
    const int depth=24+int(region_hash(seed,cx,cz,0xD0D703ull)%18u);
    const int y=std::clamp(surface-depth,12,120);
    return Site{centre_x-half_extent,y,centre_z-half_extent,
                uint32_t(region_hash(seed,cx,cz,0xD0D704ull))};
}
inline std::pair<int,int> centre(uint32_t seed,int cx,int cz){
    const int span=cell_size-2*inset;
    return {cx*cell_size+inset+int(region_hash(seed,cx,cz,0xD0D701ull)%uint64_t(span)),
            cz*cell_size+inset+int(region_hash(seed,cx,cz,0xD0D702ull)%uint64_t(span))};
}
}
#endif
