#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/fluids/Waterlogged.h"
#include "world/logic/Dispenser_Exchange.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <utility>
#include <optional>

namespace Dispenser_Flask {
using B=Block_Types;
struct Plan {
    B input;
    B output;
    B replacement; // Air means the target is not edited.
};

constexpr std::optional<Plan> plan(B item,B target,uint8_t meta,Block_Shape shape) {
    if(item==B::Empty_Flask && Waterlogged::any_water(target,shape,meta))
        return Plan{item,B::Water_Flask,B::Air};
    if(item==B::Water_Flask && target==B::Dirt)
        return Plan{item,B::Empty_Flask,B::Mud};
    return {};
}

template<class Prepare_Eject,class Replace>
bool commit(Block_Entity& device,size_t selected,const Plan& change,
            Prepare_Eject&& prepare,Replace&& replace) {
    if(selected>=device.slots.size()||device.slots[selected].type!=change.input)return false;
    return Dispenser_Exchange::exchange(device,selected,change.output,std::forward<Prepare_Eject>(prepare),
        [&]{return change.replacement==B::Air || replace(change.replacement);},
        [](const Item_Stack& slot,const Item_Stack& result){
            // Full bottles use individual slots in these devices. Empty ones
            // can return to a compatible partially filled stack.
            return result.type==B::Empty_Flask && slot.count<max_stack_for(result.type) &&
                   Item_Stack_Transfer::same(slot,result);
        });
}

}
