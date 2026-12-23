#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>

namespace Classic_Hostile_Loot {
template<class Roll>
int count(Roll&& roll,int looting,int low=0,int high=2){
    const int base=roll(low,high);
    const int tier=std::clamp(looting,0,3);
    const int bonus=tier?(roll(0,65535)*tier+32768)/65536:0;
    return std::max(0,base+bonus);
}

template<class Roll>
Block_Types zombie_rare(Roll&& roll,int looting,bool player_credit){
    using B=Block_Types;
    if(!player_credit||roll(0,9999)>=250+100*std::clamp(looting,0,3))return B::Air;
    constexpr B choices[]={B::Iron_Ingot,B::Carrot,B::Potato};
    return choices[roll(0,2)];
}
}
