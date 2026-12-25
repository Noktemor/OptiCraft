#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <optional>
namespace Snow_Layers {
using B=Block_Types;
inline constexpr B block=static_cast<B>(414);
struct Edit{B type;uint8_t meta;};
struct Harvest{int balls=0,layers=0,blocks=0;};
inline constexpr bool snow(B b) noexcept{return b==block||b==B::Snow_Block;}
// Existing crafting exchange: two layers = one ball, eight layers = block.
// Preserve every layer, including an odd remainder; no split/recombine gain.
inline constexpr Harvest harvest(B b,uint8_t meta,bool shovel,bool silk) noexcept{
    if(!shovel||!snow(b))return {};
    if(b==B::Snow_Block)return silk?Harvest{0,0,1}:Harvest{4,0,0};
    const int n=(meta&7u)+1u;
    return silk?Harvest{0,n,0}:Harvest{n/2,n%2,0};
}
// A single dusting is passable; thicker layers support a physical body
// at their visible top without turning the whole voxel into a solid cube.
inline constexpr float collision_height(uint8_t meta) noexcept {
    const auto layers=(meta&7u)+1u;
    return layers==1u?0.f:float(layers)*.125f;
}
// Eight crafted layers consolidate into the existing solid snow block.
inline constexpr std::optional<Edit> next(uint8_t meta) noexcept {
    if(meta>=7)return {};
    if(meta==6)return Edit{B::Snow_Block,0};
    return Edit{block,uint8_t(meta+1)};
}
template<class Read,class Meta,class Supported,class Blocked,class Commit>
bool stack(glm::ivec3 p,glm::ivec3 place,Read&& read,Meta&& meta,
           Supported&& supported,Blocked&& blocked,Commit&& commit){
    if(place!=p+glm::ivec3(0,1,0)||read(p)!=block||blocked(p))return false;
    const auto floor=read(p-glm::ivec3(0,1,0));
    if(!floor||!supported(*floor))return false;
    const auto edit=next(meta(p));
    return edit&&commit(p,edit->type,edit->meta);
}
}
