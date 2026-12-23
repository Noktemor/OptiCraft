#pragma once
#include "world/chunks/Orgasm_Far_Horizon.h"
#include <algorithm>
#include <cassert>
namespace Chunk_Residency {
// Only used when every column outside the protected ring is deliberately
// approximate. Padding bits are kept zero, and the strict ring is cleared
// before its ordinary per-column proof policy runs.
inline void fill_far_distant_columns(Far_Horizon_Window& w,int protectedRadius)noexcept{
    assert(w.side>0&&(w.side&1)&&w.bits.size()==(size_t(w.side)*w.side+31)/32);
    const int r=w.side/2,near=std::clamp(protectedRadius,0,r);
    std::fill(w.bits.begin(),w.bits.end(),UINT32_MAX);
    if(const unsigned tail=unsigned(size_t(w.side)*w.side&31u);tail)
        w.bits.back()=(uint32_t{1}<<tail)-1u;
    for(int z=r-near;z<=r+near;++z)for(int x=r-near;x<=r+near;++x)
        w.erase(w.x+x,w.z+z);
}
}
