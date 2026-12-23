#pragma once
#include "entities/player/Inventory.h"

namespace Silk_Mining {
inline constexpr Tool_Type tool_for(Block_Types block) noexcept{
    using B=Block_Types;
    switch(block){
        case B::Grass:return Tool_Type::Shovel;
        case B::Melon:return Tool_Type::Axe;
        case B::Stone:case B::Coal_Ore:case B::Diamond_Ore:case B::Lapis_Ore:case B::Copper_Ore:
        case B::Nether_Quartz:case B::Glowstone:case B::Sea_Lantern:return Tool_Type::Pickaxe;
        default:return Tool_Type::None;
    }
}
inline bool captures(Block_Types block,uint8_t meta,const Item_Stack& held,bool harvested){
    // Always respect the existing harvest-tier check. No block-state data
    // is carried by the drop; stateful or waterlogged variants fail shut.
    const auto required=tool_for(block);
    return harvested&&meta==0&&required!=Tool_Type::None&&held.enchant_silk_touch==1&&
           valid_silk_touch(held)&&get_block_props(held.type).tool_type==required;
}
}
