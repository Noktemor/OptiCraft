#pragma once
#include "world/structures/Nether_Structures.h"
#include <array>
#include <cstdint>

namespace Nether_Glowstone {
inline constexpr int cell=48, reach=2, scan_lo=5, scan_hi=43, min_height=40, max_height=218;
struct Point {int x,y,z;};
struct Site {int x,z;uint64_t hash;};
inline Site site(uint32_t seed,int cx,int cy,int cz){
    const auto h=Nether_Structures::hash(seed^(uint32_t(cy)*0x9e3779b9u),cx,cz,0x474c4f5753544f4eull);
    return {cx*cell+8+int((h>>9u)%32u),cz*cell+8+int((h>>20u)%32u),h};
}
template<class Air,class Put>
void hanging(Point p,uint64_t hash,Air&& air,Put&& put){
    constexpr std::array<std::array<int,2>,4> dirs{{{1,0},{0,1},{-1,0},{0,-1}}};
    constexpr int max_depth=4;
    const int height=2+int((hash>>32u)%3u);
    for(int y=0;y<height&&y<max_depth;++y){
        const int wy=p.y-y;
        if(!air(p.x,wy,p.z))break;
        put(p.x,wy,p.z);
        for(unsigned d=0;d<dirs.size();++d){
            const auto [dx,dz]=dirs[d];
            const unsigned pick=unsigned((hash>>(d*5u+3u+unsigned(y)))&7u);
            const int reach_here=y==0?(pick>=5?1:0):y==1?(pick>=6?2:1):(pick>=4?1:0);
            for(int r=1;r<=reach_here;++r){
                const int x=p.x+dx*r,z=p.z+dz*r;
                if(!air(x,wy,z))break;
                put(x,wy,z);
            }
        }
    }
}
}
