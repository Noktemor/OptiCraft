#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/crafting/Infusion.h"
#include <algorithm>
#include <cstdint>
namespace Copper_Meter {
inline constexpr uint8_t subtract_bit=4u;
inline int output(uint8_t meta){return (meta>>4u)&15u;}
inline int compare(int rear,int side,bool subtract){rear=std::clamp(rear,0,15);side=std::clamp(side,0,15);return subtract?std::max(0,rear-side):(rear>=side?rear:0);}
inline int fullness(const Block_Entity& e,const Block_Entity* paired=nullptr){
    double sum=0.;size_t count=0;bool occupied=false;
    const auto add=[&](const Block_Entity& x){for(const auto& s:x.slots){++count;if(s.is_empty())continue;occupied=true;sum+=std::clamp(double(s.count)/max_stack_for(s.type),0.,1.);}};
    add(e);if(paired)add(*paired);
    return occupied&&count?std::clamp(1+static_cast<int>(14.*sum/double(count)),1,15):0;
}
inline int infusion_fullness(const Block_Entity& e){
    if(!Infusion::batch_layout(e))return 0;
    using namespace Block_Entity_Slots;
    double filled=0.;
    for(const auto i:{infusion_vessels[0],infusion_vessels[1],infusion_vessels[2],infusion_reagent,infusion_fuel}){
        const auto& s=e.slots[i];
        if(s.is_empty())continue;
        const bool flask=i!=infusion_reagent&&i!=infusion_fuel&&Infusion::vessel(s.type);
        filled+=std::clamp(double(s.count)/(flask?1:max_stack_for(s.type)),0.,1.);
    }
    return filled>0.?1+static_cast<int>(14.*filled/5.):0;
}
}
