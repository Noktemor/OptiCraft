#pragma once
#include "world/crafting/Reed_Rules.h"
namespace Cactus_Rules {
using Reed_Rules::B;using Reed_Rules::Support;
template<class Read,class Solid> Support support(glm::ivec3 pos,Read&& read,Solid&& solid){
    const auto below=read(pos-glm::ivec3(0,1,0));
    if(below&&*below!=B::Sand&&*below!=B::Red_Sand&&*below!=B::Cactus)return Support::Invalid;
    bool unknown=!below;
    for(auto d:Reed_Rules::sides){
        auto b=read(pos+d);
        if(b&&(solid(*b)||*b==B::Lava))return Support::Invalid;
        unknown|=!b;
    }
    return unknown?Support::Unknown:Support::Valid;
}
}
