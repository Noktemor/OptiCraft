#pragma once
#include "world/blocks/Block_Entity.h"
#include <algorithm>
#include <functional>
#include <utility>

namespace Dispenser_Exchange {
template<class Prepare_Eject,class Edit>
bool exchange(Block_Entity& device,size_t selected,Block_Types result,Prepare_Eject&& prepare_eject,Edit&& edit) {
    if(device.type!=Block_Entity_Type::Copper_Dispenser||selected>=device.slots.size()||
       device.slots[selected].is_empty()||result==Block_Types::Air)return false;
    auto& source=device.slots[selected];
    Item_Stack output{result,1};
    auto* destination=&source;
    std::function<void()> publish;
    if(source.count>1){
        const auto free=std::find_if(device.slots.begin(),device.slots.end(),[](const auto& s){return s.is_empty();});
        destination=free==device.slots.end()?nullptr:&*free;
        if(!destination&&(!prepare_eject(output,publish)||!publish))return false;
    }
    if(!edit())return false;
    if(destination==&source){source=std::move(output);return true;}
    if(destination)*destination=std::move(output);
    else publish();
    --source.count;
    return true;
}
}
