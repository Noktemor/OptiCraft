#pragma once
#include "world/fluids/Waterlogged.h"
namespace Frost_Step {
using B=Block_Types;
inline constexpr uint8_t marker=1; // sparse metadata identifies saved temporary ice
inline constexpr int load_ticks=40;
inline constexpr int radius(int level) noexcept {return level==1?3:level==2?4:0;}
inline constexpr bool eligible(B current,uint8_t meta,B above,B below) noexcept{
    return current==B::Water&&meta==0&&above==B::Air&&!Waterlogged::aquatic(below);
}
inline constexpr int thaw_ticks(int x,int z) noexcept{
    // Spatial spread (5–8 s at 20 fluid ticks/s), including negative coords.
    return 100+int((uint32_t(x)*0x9e3779b9u^uint32_t(z)*0x85ebca6bu)%61u);
}
inline constexpr int treasure_level(unsigned roll) noexcept{
    auto n=roll&15u;return n==0?2:n<4?1:0;
}
template<class F> void for_each(int level,F&& visit){
    const int r=radius(level);
    if(r)for(int z=-r;z<=r;++z)for(int x=-r;x<=r;++x)if(x*x+z*z<=r*r)visit(x,z);
}
}
