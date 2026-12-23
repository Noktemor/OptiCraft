#pragma once
#include "entities/player/Inventory.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <new>

namespace Sporeback_Provision {
constexpr bool eligible(bool sporeback,bool adult,bool alive,bool survival) noexcept {
    return sporeback && adult && alive && survival;
}

// Like filling a milk bucket, this spends one actual held container and
// makes exactly one serving in the same inventory transaction. A lone bowl
// can free its own slot. A named or otherwise changed container is not lost.
inline bool fill_bowl(Inventory& inventory,bool sporeback,bool adult,bool alive,bool survival) {
    using B=Block_Types;
    if(!eligible(sporeback,adult,alive,survival))return false;
    try {
        const auto held=inventory.get_selected_stack();
        if(held.is_empty() || !Item_Stack_Transfer::same(held,Item_Stack{B::Wooden_Bowl,1}))return false;
        return inventory.exchange_resources(B::Wooden_Bowl,1,B::Mushroom_Stew,1,nullptr,nullptr,true)
               ==Inventory::Exchange_Result::Success;
    } catch(const std::bad_alloc&) {
        return false;
    }
}
}
