#pragma once
#include "world/crafting/Mushroom_Blocks.h"
#include <glm/vec3.hpp>
#include <vector>
#include <utility>
#include <cstdlib>
namespace Mushroom_Growth {
inline constexpr int far_red=250,far_brown=251;
inline constexpr bool far_kind(int kind)noexcept{return kind==far_red||kind==far_brown;}
inline constexpr B far_species(int kind)noexcept{return kind==far_red?B::Mushroom:B::Brown_Mushroom;}
inline std::vector<std::pair<glm::ivec3,B>> shape(glm::ivec3 p,B species){
    std::vector<std::pair<glm::ivec3,B>> plan;plan.reserve(64);
    if(!small(species))return plan;
    const bool red=species==B::Mushroom;
    for(int y=0;y<(red?5:4);++y)plan.emplace_back(p+glm::ivec3(0,y,0),stem);
    if(red){
        for(int y=3;y<=4;++y)for(int z=-2;z<=2;++z)for(int x=-2;x<=2;++x)
            if((std::abs(x)==2||std::abs(z)==2)&&!(std::abs(x)==2&&std::abs(z)==2))
                plan.emplace_back(p+glm::ivec3(x,y,z),red_cap);
        for(int z=-1;z<=1;++z)for(int x=-1;x<=1;++x)plan.emplace_back(p+glm::ivec3(x,5,z),red_cap);
    }else{
        for(int z=-2;z<=2;++z)for(int x=-2;x<=2;++x)
            if(!(std::abs(x)==2&&std::abs(z)==2))plan.emplace_back(p+glm::ivec3(x,4,z),brown_cap);
    }
    return plan;
}
}
