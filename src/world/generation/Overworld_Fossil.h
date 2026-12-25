#pragma once
#include "world/blocks/Bone_Block.h"
#include <glm/vec3.hpp>
#include <cstdint>
#include <optional>
#include <limits>
#include <vector>

namespace Overworld_Fossil {
inline constexpr int spacing=96,reach=7,height=4;
struct Site { glm::ivec3 root; uint8_t variant; uint32_t salt; };
struct Cell { glm::ivec3 pos; Block_Types type; uint8_t meta; };
inline uint64_t mix(uint64_t h) noexcept {
    h^=h>>29;h*=0xbf58476d1ce4e5b9ULL;h^=h>>32;return h;
}
inline std::optional<Site> anchor(int gx,int gz,uint32_t seed) noexcept {
    const auto h=mix(uint64_t(seed)^uint64_t(int64_t(gx))*0x9e3779b185ebca87ULL^
                         uint64_t(int64_t(gz))*0xc2b2ae3d27d4eb4fULL^0x75a4ac985611fa23ULL);
    if(h%100u>=46u)return {};
    const int64_t x=int64_t(gx)*spacing+8+int((h>>8)%80u),
                  z=int64_t(gz)*spacing+8+int((h>>24)%80u);
    if(x<INT32_MIN+64||x>INT32_MAX-64||z<INT32_MIN+64||z>INT32_MAX-64)return {};
    return Site{{int(x),24+int((h>>40)%21u),int(z)},uint8_t((h>>51)&7u),uint32_t(h>>16)};
}
// Original skeleton silhouettes: a rib cage with articulated vertebrae,
// or a wide skull/jaw. The same list is intersected by every section.
inline std::vector<Cell> shape(const Site& s){
    using B=Block_Types;
    const bool rotate=s.variant&1u,skull=s.variant&2u,longer=s.variant&4u;
    const auto longitudinal=rotate?Block_Meta::axis_z:Block_Meta::axis_x;
    const auto lateral=rotate?Block_Meta::axis_x:Block_Meta::axis_z;
    std::vector<Cell> out;out.reserve(96);
    const auto put=[&](int u,int y,int v,uint8_t ax){
        const glm::ivec3 p=s.root+(rotate?glm::ivec3(v,y,u):glm::ivec3(u,y,v));
        const auto h=mix(uint64_t(s.salt)^uint64_t(uint32_t(u+31))*571u^
            uint64_t(uint32_t(v+31))*1723u^uint64_t(y)*110009u);
        const bool coal=(h%100u)<13u;
        out.push_back({p,coal?B::Coal_Ore:Bone_Block::block,coal?uint8_t(0):ax});
    };
    if(!skull){
        const int half=longer?6:4;
        for(int u=-half;u<=half;++u)put(u,0,0,longitudinal);
        for(int u=-half+1;u<half;u+=2)for(int sign:{-1,1}){
            put(u,0,sign,lateral);put(u,0,2*sign,lateral);
            put(u,1,2*sign,Block_Meta::axis_y);put(u,1,3*sign,lateral);
            put(u,2,3*sign,Block_Meta::axis_y);put(u,2,2*sign,lateral);
        }
    }else{
        const int half=longer?5:4;
        for(int u=-half;u<=half;++u)for(int sign:{-1,1}){
            put(u,0,2*sign,longitudinal);
            if(u>=-half+2){put(u,2,3*sign,longitudinal);put(u,3,2*sign,longitudinal);}
        }
        for(int v=-1;v<=1;++v)put(-half,0,v,lateral);
        for(int v=-2;v<=2;++v)put(half,2,v,lateral);
        for(int v=-1;v<=1;++v)put(half,3,v,lateral);
        for(int sign:{-1,1}){put(half,1,3*sign,Block_Meta::axis_y);put(-half+2,1,3*sign,Block_Meta::axis_y);}
        put(-half+1,0,0,longitudinal);
    }
    return out;
}
inline constexpr bool host(Block_Types b) noexcept{
    return b==Block_Types::Stone||b==Block_Types::Deep_Stone||b==Block_Types::Coal_Ore;
}
}
