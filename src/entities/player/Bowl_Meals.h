#pragma once
#include "world/blocks/Block_Types.h"
#include <new>
namespace Bowl_Meals {
inline constexpr bool is_meal(Block_Types type) {
    return type==Block_Types::Forest_Stew||type==Block_Types::Fish_Chowder||type==Block_Types::Beetroot_Soup
        ||type==Block_Types::Rabbit_Stew||type==Block_Types::Mushroom_Stew;
}

// Reserve space for the returned bowl, then apply hunger exactly once and
// commit the inventory exchange. A single serving frees its own slot, so
// a full backpack is not a reason to lose the bowl.
template<class Inventory,class Eat>
bool consume(Inventory& inventory,Block_Types meal,Eat&& eat) {
    if(!is_meal(meal))return false;
    auto commit=[&]() noexcept {
        try { return eat(); }
        catch(const std::bad_alloc&) { return false; }
    };
    const auto apply=+[](void* context) noexcept {return (*static_cast<decltype(commit)*>(context))();};
    return inventory.exchange_resources(meal,1,Block_Types::Wooden_Bowl,1,nullptr,nullptr,true,apply,&commit)
        ==Inventory::Exchange_Result::Success;
}
}
