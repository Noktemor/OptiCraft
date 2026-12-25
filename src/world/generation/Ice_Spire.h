#pragma once
#include <glm/vec3.hpp>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <vector>
namespace Ice_Spire {
inline constexpr int spacing=23,reach=2,max_height=13;
inline constexpr int far_kind=252;
struct Site {int x,z;uint8_t variant;};
inline std::optional<Site> anchor(int gx,int gz,uint32_t seed)noexcept{
    uint64_t h=uint64_t(seed)^uint64_t(int64_t(gx))*0x9e3779b185ebca87ULL^
        uint64_t(int64_t(gz))*0xc2b2ae3d27d4eb4fULL^0x12f23b519d5c764aULL;
    h^=h>>29;h*=0xbf58476d1ce4e5b9ULL;h^=h>>32;
    if(h%100u>=46u)return {};
    const int64_t x=int64_t(gx)*spacing+4+int((h>>8u)%15u),
                  z=int64_t(gz)*spacing+4+int((h>>25u)%15u);
    if(x<INT32_MIN+64||x>INT32_MAX-64||z<INT32_MIN+64||z>INT32_MAX-64)return {};
    return Site{int(x),int(z),uint8_t((h>>48u)&15u)};
}
inline constexpr int height(uint8_t variant)noexcept{return 6+int(variant&7u);}
inline std::vector<glm::ivec3> shape(glm::ivec3 root,uint8_t variant){
    const int h=height(variant),wide=int((variant>>3u)&1u);
    std::vector<glm::ivec3> out;out.reserve(128);
    for(int y=0;y<h;++y){
        // Five-cell grounded foot, flared low body, stepped taper, single tip.
        const int r=y>=h-2?0:(wide&&y>=1&&y<h/2?2:1);
        for(int z=-r;z<=r;++z)for(int x=-r;x<=r;++x){
            if(r==1&&std::abs(x)+std::abs(z)>1)continue;
            if(r==2&&std::abs(x)+std::abs(z)>3)continue;
            out.push_back(root+glm::ivec3(x,y,z));
        }
    }
    return out;
}
}
