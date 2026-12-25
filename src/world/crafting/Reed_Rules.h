#pragma once
#include "world/blocks/Block_Types.h"
#include "world/crafting/Soil_Blocks.h"
#include <glm/glm.hpp>
#include <array>
#include <optional>
namespace Reed_Rules {
using B=Block_Types;
enum class Support { Valid, Invalid, Unknown };
inline constexpr int natural_height=3;
// Roughly one growth per ordinary crop stage; the caller accrues only
// resident simulation time. Player-built taller columns do not grow.
inline constexpr float grow_seconds=240.f;
inline constexpr std::array<glm::ivec3,4> sides{{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}};
inline constexpr bool soil(B b){return b==B::Grass||b==B::Dirt||b==B::Sand||b==B::Red_Sand||
    b==Soil_Blocks::coarse_dirt||b==Soil_Blocks::podzol;}
template<class Read,class IsWater> Support support(glm::ivec3 pos,Read&& read,IsWater&& is_water){
    auto ground=read(pos-glm::ivec3(0,1,0));
    if(!ground)return Support::Unknown;
    if(*ground==B::Reed)return Support::Valid;
    if(!soil(*ground))return Support::Invalid;
    bool unknown=false;
    for(auto d:sides){
        const auto p=pos-glm::ivec3(0,1,0)+d;
        auto b=read(p);
        if(b&&is_water(p,*b))return Support::Valid;
        unknown|=!b;
    }
    return unknown?Support::Unknown:Support::Invalid;
}
template<class Read> Support support(glm::ivec3 pos,Read&& read){
    return support(pos,read,[](glm::ivec3,B b){return b==B::Water;});
}
// A missing below-neighbor is never proof that the column is shorter.
template<class Read> std::optional<int> height(glm::ivec3 pos,Read&& read,B plant=B::Reed){
    int n=1;
    for(int i=1;i<natural_height;++i){
        auto below=read(pos-glm::ivec3(0,i,0));
        if(!below)return {};
        if(*below!=plant)break;
        ++n;
    }
    return n;
}
}
