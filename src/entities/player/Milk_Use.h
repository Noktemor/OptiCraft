#pragma once
#include "world/blocks/Block_Types.h"

namespace Milk_Use {
inline constexpr float seconds=1.6f;
constexpr bool can_milk(bool cow,bool adult,bool alive) noexcept {return cow&&adult&&alive;}

template<class Inventory>
bool fill_bucket(Inventory& inv) {
    using R=typename Inventory::Exchange_Result;
    // Even Creative does an exact conversion here; it can obtain more from the catalog.
    return inv.exchange_resources(Block_Types::Iron_Bucket,1,Block_Types::Milk_Bucket,1,nullptr,nullptr,true)==R::Success;
}
template<class Inventory,class Clear>
bool drink_bucket(Inventory& inv,bool survival,Clear&& clear) {
    using R=typename Inventory::Exchange_Result;
    if(!inv.has_selected_resource(Block_Types::Milk_Bucket))return false;
    if(survival&&inv.exchange_resources(Block_Types::Milk_Bucket,1,Block_Types::Iron_Bucket,1,nullptr,nullptr,true)!=R::Success)return false;
    clear(); // Player effect/snapshot state is cleared only after payment.
    return true;
}
}
