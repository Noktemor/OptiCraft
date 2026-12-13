#pragma once
#include "world/blocks/Block_Entity.h"
#include <algorithm>
#include <utility>

namespace Dispenser_Flask {
// Полная колба здесь занимает отдельный слот. Если ячейки нет,
// сначала гарантируем выдачу наружу, и только потом расходуем пустую.
template<class Eject>
bool fill(Block_Entity& device,size_t selected,Eject&& eject){
    using B=Block_Types;
    if(device.type!=Block_Entity_Type::Copper_Dispenser||selected>=device.slots.size())return false;
    auto& source=device.slots[selected];
    if(source.is_empty()||source.type!=B::Empty_Flask)return false;
    Item_Stack water{B::Water_Flask,1};
    if(source.count==1){source=std::move(water);return true;}
    const auto free=std::find_if(device.slots.begin(),device.slots.end(),[](const auto& slot){return slot.is_empty();});
    if(free!=device.slots.end())*free=std::move(water);
    else if(!eject(water))return false;
    --source.count;
    return true;
}
}
