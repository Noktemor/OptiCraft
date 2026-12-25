#pragma once
#include "world/blocks/Lily_Pad.h"
#include <glm/vec2.hpp>
#include <array>
#include <cstdint>
#include <optional>
#include <limits>
namespace Natural_Lily_Pad {
inline constexpr int spacing=8;
struct Site{glm::ivec2 center;uint8_t pattern;};
inline std::optional<Site> anchor(int gx,int gz,uint32_t seed) noexcept{
    uint64_t h=uint64_t(seed)^uint64_t(int64_t(gx))*0x9e3779b185ebca87ULL^
        uint64_t(int64_t(gz))*0xc2b2ae3d27d4eb4fULL^0x8cb76e24d396f2a1ULL;
    h^=h>>29;h*=0xbf58476d1ce4e5b9ULL;h^=h>>32;
    if(h%100u>=55u)return {};
    const int64_t x=int64_t(gx)*spacing+2+int((h>>8)&3u),
                  z=int64_t(gz)*spacing+2+int((h>>24)&3u);
    if(x<INT32_MIN+128||x>INT32_MAX-128||z<INT32_MIN+128||z>INT32_MAX-128)return {};
    return Site{{int(x),int(z)},uint8_t((h>>44)&7u)};
}
// One, two or three nearby leaves, all inside the same 8x8 stable cell.
inline unsigned points(const Site& a,std::array<glm::ivec2,3>& out) noexcept{
    out[0]=a.center;unsigned n=1;
    const int sign=(a.pattern&1u)?1:-1;
    if(a.pattern&2u)out[n++]=a.center+glm::ivec2(sign,1);
    if(a.pattern&4u)out[n++]=a.center+glm::ivec2(-sign,-1);
    return n;
}
}
