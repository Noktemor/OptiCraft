#pragma once
#include "entities/player/Inventory.h"
#include "world/crafting/Mushroom_Blocks.h"
#include "world/crafting/Soil_Blocks.h"
#include "world/blocks/Packed_Ice.h"
#include "world/blocks/Glass_Panes.h"
#include "world/blocks/Bookshelf.h"
#include "world/crafting/Clay_Items.h"
#include "world/fluids/Waterlogged.h"
#include "world/crafting/Leaf_Decay.h"

namespace Silk_Mining {
inline constexpr Tool_Type tool_for(Block_Types block) noexcept{
    using B=Block_Types;
    if(Glass_Panes::fragile(block))return Tool_Type::Pickaxe;
    if(Leaf_Decay::leaf(block))return Tool_Type::Axe;
    switch(block){
        case B::Gravel:case Clay_Items::packed:case B::Grass:case Soil_Blocks::podzol:case Mushroom_Growth::mycelium:return Tool_Type::Shovel;
        case Bookshelf::block:case B::Melon:case Mushroom_Growth::stem:case Mushroom_Growth::red_cap:case Mushroom_Growth::brown_cap:return Tool_Type::Axe;
        case static_cast<B>(1337):case B::Stone:case B::Coal_Ore:case B::Diamond_Ore:case B::Lapis_Ore:case B::Copper_Ore:
        case B::Nether_Quartz:case B::Glowstone:case B::Sea_Lantern:case B::Ice:case Packed_Ice::block:return Tool_Type::Pickaxe;
        default:return Tool_Type::None;
    }
}
inline bool captures(Block_Types block,uint8_t meta,const Item_Stack& held,bool harvested){
    // Always respect the existing harvest-tier check. No block-state data
    // is carried by the drop; stateful variants fail shut; a pane may discard only its water-source flag.
    const auto required=tool_for(block);
    const bool recoverable=meta==0||(Glass_Panes::pane(block)&&meta==Waterlogged::bit)||
        (Leaf_Decay::leaf(block)&&meta==Leaf_Decay::persistent_bit);
    return harvested&&recoverable&&required!=Tool_Type::None&&held.enchant_silk_touch==1&&
           valid_silk_touch(held)&&get_block_props(held.type).tool_type==required;
}
}
