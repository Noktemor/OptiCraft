#pragma once
#include "world/blocks/Block_Entity.h"
#include <algorithm>
#include <functional>
#include <utility>

namespace Dispenser_Exchange {
struct No_Merge { bool operator()(const Item_Stack&,const Item_Stack&) const {return false;} };
template<class Prepare_Eject,class Edit,class Merge=No_Merge>
bool exchange(Block_Entity& device,size_t selected,Block_Types result,Prepare_Eject&& prepare_eject,Edit&& edit,Merge&& merge={}) {
    if(device.type!=Block_Entity_Type::Copper_Dispenser||selected>=device.slots.size()||
       device.slots[selected].is_empty()||result==Block_Types::Air)return false;
    auto& source=device.slots[selected];
    Item_Stack output{result,1};
    auto* destination=&source;
    std::function<void()> publish;
    if(source.count>1){
        const auto free=std::find_if(device.slots.begin(),device.slots.end(),[&](const auto& s){return &s!=&source&&(s.is_empty()||merge(s,output));});
        destination=free==device.slots.end()?nullptr:&*free;
        if(!destination&&(!prepare_eject(output,publish)||!publish))return false;
    }
    if(!edit())return false;
    if(destination==&source){source=std::move(output);return true;}
    if(destination){
        if(destination->is_empty()) *destination=std::move(output);
        else ++destination->count;
    }
    else publish();
    --source.count;
    return true;
}
}
