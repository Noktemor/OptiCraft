#pragma once
#include "world/progression/Advancement_Ledger.h"
#include "world/blocks/Block_Types.h"

namespace Advancements::Material {
inline constexpr std::array ids{Id::Iron,Id::Diamond,Id::Cobblestone,Id::Stone_Pick,
    Id::Iron_Pick,Id::Iron_Armor,Id::Diamond_Armor,Id::Lava_Bucket};

constexpr Id for_item(Block_Types type) noexcept {
    using B=Block_Types;
    switch(type){
        case B::Iron_Ingot:return Id::Iron;
        case B::Diamond:return Id::Diamond;
        case B::Cobblestone:return Id::Cobblestone;
        case B(87):return Id::Stone_Pick; // registered Stone Pickaxe
        case B(92):return Id::Iron_Pick;  // registered Iron Pickaxe
        case B::Iron_Helmet:case B::Iron_Chestplate:case B::Iron_Leggings:case B::Iron_Boots:
            return Id::Iron_Armor;
        case B::Diamond_Helmet:case B::Diamond_Chestplate:case B::Diamond_Leggings:case B::Diamond_Boots:
            return Id::Diamond_Armor;
        case B::Lava_Bucket:return Id::Lava_Bucket;
        default:return Id::Count;
    }
}
inline bool any_pending(const Ledger& ledger) noexcept {
    return std::ranges::any_of(ids,[&](Id id){return ledger.eligible(id);});
}
}
