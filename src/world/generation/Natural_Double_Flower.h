#pragma once
#include "world/crafting/Double_Flower.h"
#include <glm/vec2.hpp>
#include <array>
#include <optional>
#include <cstdint>
namespace Natural_Double_Flower {
inline constexpr int spacing=16;
struct Site{glm::ivec2 center;uint8_t pattern;};
inline std::optional<Site> anchor(int gx,int gz,uint32_t seed) noexcept{
    uint64_t h=uint64_t(seed)^uint64_t(int64_t(gx))*0x9e3779b185ebca87ULL^
        uint64_t(int64_t(gz))*0xc2b2ae3d27d4eb4fULL^0xb4b82e39f0a6a9d1ULL;
    h^=h>>30;h*=0xbf58476d1ce4e5b9ULL;h^=h>>27;h*=0x94d049bb133111ebULL;h^=h>>31;
    if(h%100u>=58u)return {};
    const int64_t x=int64_t(gx)*spacing+4+int((h>>8)&7u),z=int64_t(gz)*spacing+4+int((h>>24)&7u);
    if(x<INT32_MIN+128||x>INT32_MAX-128||z<INT32_MIN+128||z>INT32_MAX-128)return {};
    return Site{{int(x),int(z)},uint8_t((h>>40)&15u)};
}
inline std::optional<Site> grass_anchor(int gx,int gz,uint32_t seed) noexcept{
    return anchor(gx,gz,seed^0x7a0c6df1u);
}
inline unsigned points(const Site& a,std::array<glm::ivec2,6>& out) noexcept{
    unsigned n=0;out[n++]=a.center;
    const int sign=(a.pattern&1u)?1:-1;
    out[n++]=a.center+glm::ivec2(sign,0);
    out[n++]=a.center+glm::ivec2(0,sign);
    if(a.pattern&2u)out[n++]=a.center+glm::ivec2(-2*sign,1);
    if(a.pattern&4u)out[n++]=a.center+glm::ivec2(sign,-2*sign);
    if(a.pattern&8u)out[n++]=a.center+glm::ivec2(-1,-sign);
    return n;
}
}
