#pragma once
#include "entities/player/Inventory.h"
#include <algorithm>

namespace Sheep_Meat {
template<class Roll,class Emit>
void publish(Roll&& rng,bool baby,bool heated,int looting,Block_Types fleece,Emit&& emit){
    if(baby)return;
    constexpr int samples=1<<24;
    const int base=rng(1,2);
    const int level=std::clamp(looting,0,3);
    const int bonus=level?(rng(0,samples-1)*level+samples/2)/samples:0;
    emit(Item_Stack{heated?Block_Types::Cooked_Mutton:Block_Types::Raw_Mutton,base+bonus});
    if(fleece!=Block_Types::Air)emit(Item_Stack{fleece,1});
}
}
