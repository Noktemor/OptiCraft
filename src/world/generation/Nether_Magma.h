#pragma once
#include "world/blocks/Magma_Block.h"
#include <algorithm>
#include <cstdint>
#include <cstdlib>

// Sparse exposed hot-rock patches near the lower Nether lava level. This is
// an ordered decoration, shared by resident CPU generation and GPU overlay.
namespace Nether_Magma {
inline constexpr int cell=16, radius=2;
inline constexpr int min_y=16,max_y=63;
inline constexpr int divide(int p) noexcept{return p/cell-int(p<0&&p%cell!=0);}
inline constexpr uint32_t hash(uint32_t x) noexcept {
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);
}
struct Site{int x,y,z;uint32_t seed;};
inline constexpr Site site(uint32_t seed,int cx,int cz) noexcept{
    const uint32_t h=hash(seed^hash(uint32_t(cx)*0x9e3779b9u)^hash(uint32_t(cz)*0x85ebca6bu)^0x4d41474du);
    return {cx*cell+3+int(h%10u),22+int((h>>11)%34u),cz*cell+3+int((h>>5)%10u),h};
}
inline constexpr bool host(Block_Types b) noexcept {
    return b==Block_Types::Nether_Rock||b==Block_Types::Basalt||b==Block_Types::Scoria;
}
inline constexpr bool exposed(Block_Types b) noexcept {return b==Block_Types::Air||b==Block_Types::Lava;}
template<class Read,class Put>
void emit(uint32_t seed,int x0,int y0,int z0,Read&& read,Put&& put){
    if(y0+31<min_y||y0>max_y)return;
    // Anchors and their radii stay within their independent 16x16 cell.
    // Vertical search is global, then clipped to the requested section.
    for(int cz=divide(z0);cz<=divide(z0+31);++cz)for(int cx=divide(x0);cx<=divide(x0+31);++cx){
        const auto p=site(seed,cx,cz);
        if((p.seed>>28)%4==0||(std::abs(p.x)<=44&&std::abs(p.z)<=44))continue;
        const int lo=std::max(min_y,p.y-5),hi=std::min(max_y,p.y+5);
        if(hi<y0||lo>y0+31)continue;
        int surface=-1;
        for(int y=hi;y>=lo;--y)
            if(host(read(p.x,y,p.z))&&exposed(read(p.x,y+1,p.z))){surface=y;break;}
        if(surface<y0||surface>y0+31)continue;
        for(int dz=-radius;dz<=radius;++dz)for(int dx=-radius;dx<=radius;++dx){
            const int d2=dx*dx+dz*dz;if(d2>4)continue;
            if(d2==4&&(hash(p.seed^uint32_t((dx+2)*5+dz+2))&1u)==0)continue;
            const int x=p.x+dx,z=p.z+dz;
            if(x<x0||x>x0+31||z<z0||z>z0+31)continue;
            if(host(read(x,surface,z))&&exposed(read(x,surface+1,z)))put(x,surface,z);
        }
    }
}
}
