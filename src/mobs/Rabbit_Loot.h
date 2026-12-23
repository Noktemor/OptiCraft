#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>

namespace Rabbit_Loot {
struct Reward { int hide=0, meat=0, foot=0, xp=0; Block_Types flesh=Block_Types::Raw_Rabbit; };

// Independent base pools. The Java looting bonus rounds a uniform fraction
// times the level for each pool; adding a uniform integer would bias level 2/3.
template<class Roll>
Reward roll(Roll&& rng, bool baby, bool heated, bool credited, int looting) {
    Reward out;
    if(baby)return out;
    out.flesh=heated?Block_Types::Cooked_Rabbit:Block_Types::Raw_Rabbit;
    looting=std::clamp(looting,0,3);
    const auto count=[&]{
        constexpr int samples=1<<24;
        const int base=rng(0,1);
        return base+(looting?(rng(0,samples-1)*looting+samples/2)/samples:0);
    };
    out.hide=count();
    out.meat=count();
    if(credited){
        out.xp=rng(1,3);
        out.foot=rng(1,100)<=(10+3*looting)?1:0;
    }
    return out;
}

template<class Emit>
void publish(const Reward& r,Emit&& emit) {
    if(r.hide)emit(Block_Types::Rabbit_Hide,r.hide);
    if(r.meat)emit(r.flesh,r.meat);
    if(r.foot)emit(Block_Types::Rabbit_Foot,r.foot);
}
}
