#pragma once
#include "world/fishing/Fishing_Line.h"
#include "world/enchanting/Enchant_Catalog.h"
#include "world/enchanting/Spark_Repair.h"
#include "world/fluids/Frost_Step.h"
#include <cstdint>

namespace Fishing_Loot {
// Only quality-bearing catches consume the independent quality RNG draw.
constexpr bool needs_quality(Block_Types type) noexcept {
    using B=Block_Types;
    return type==B::Enchanted_Book||type==B::Fishing_Rod||type==B::Bow||type==B::Leather_Boots;
}
inline Item_Stack materialize(Block_Types type,Group category,unsigned quality) {
    using B=Block_Types;
    Item_Stack item{type,1};
    if(type==B::Enchanted_Book){
        item.enchant_frost_step=Frost_Step::treasure_level(quality);
        item.enchant_mending=Spark_Repair::fishing_treasure(quality)?1:0;
        if(!item.enchant_frost_step&&!item.enchant_mending)item.enchant_durability=1;
        return item;
    }
    if(!needs_quality(type))return item;
    if(category==Group::Treasure){
        if(type==B::Bow)item.enchant_bow_force=1+int((quality>>8)%4u);
        if(type==B::Fishing_Rod){
            item.enchant_water_call=1+int((quality>>8)%3u);
            if(quality&0x10000u)Enchanting::commit_level(item,Enchanting::Kind::Lucky_Float,1+int((quality>>17)%3u));
        }
        if(quality&0x8000u)item.enchant_durability=1+int((quality>>20)%2u);
    }
    const int max=effective_max_durability(item);
    if(max>1){
        const unsigned damage_percent=category==Group::Junk?60+quality%30u:20+quality%60u;
        item.damage=int(std::clamp<std::uint64_t>(std::uint64_t(max)*damage_percent/100u,1u,unsigned(max-1)));
    }
    return item;
}
}
