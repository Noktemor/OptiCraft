#pragma once
#include "world/crafting/Farming_Rules.h"
#include "world/logic/Hopper.h"

namespace Compost_Transfer {
inline bool usable(const Item_Stack& slot) {
    return !slot.is_empty()&&valid_survey_ref(slot)&&Farming_Rules::compostable(slot.type);
}

template<class Feed>
bool feed_one(Item_Stack& slot,int level,Feed&& feed) {
    if(level<0||level>=7||!usable(slot))return false;
    // Crop_Manager commits the block and maturation first. A rejected
    // write must not consume the ingredient, including on a full queue.
    if(!feed(slot.type))return false;
    if(--slot.count<=0)slot={};
    return true;
}

template<class Feed>
bool feed_from_hopper(Block_Entity& hopper,int level,Feed&& feed) {
    if(hopper.type!=Block_Entity_Type::Hopper||level<0||level>=7)return false;
    for(auto& slot:hopper.slots)
        if(usable(slot))return feed_one(slot,level,feed);
    return false;
}

template<class Collect>
bool collect_into_hopper(Block_Entity& hopper,int level,Collect&& collect) {
    if(hopper.type!=Block_Entity_Type::Hopper||level!=8)return false;
    // Prepare the receiver before resetting the block. Publication after
    // the committed world write is just a vector swap (cannot allocate).
    auto next=hopper;
    Item_Stack meal{Block_Types::Bone_Meal,1};
    if(!Hopper::insert_one(meal,next,0,next.slots.size())||!collect())return false;
    hopper.slots.swap(next.slots);
    return true;
}
}
