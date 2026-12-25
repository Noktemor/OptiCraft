#pragma once
#include "world/crafting/Soil_Blocks.h"
#include "world/blocks/Wall_Vine.h"
namespace Plant_Harvest {
using B=Block_Types;
inline constexpr bool leaves(B b) noexcept{
    switch(b){
        case B::Oak_Leaf:case B::Birch_Leaves:case B::Spruce_Leaves:case B::Jungle_Leaves:
        case B::Acacia_Leaves:case B::Slimewood_Leaves:case B::Beech_Leaves:case B::Redwood_Leaves:
        case B::Mangrove_Leaves:case B::Willow_Leaves:case B::Skywood_Leaves:case B::Glowwood_Leaves:
        case B::Baobab_Leaves:case B::Palm_Leaves:case B::Cherry_Leaves:case B::Aspen_Leaves:return true;
        default:return false;
    }
}
inline constexpr bool dry_bush(B b) noexcept{return b==B::Dry_Bush||b==B::Dead_Bush;}
inline constexpr bool floor_plant(B b) noexcept{
    return b==B::Tall_Grass||b==static_cast<B>(29)||b==B::Fern||dry_bush(b);
}
inline constexpr bool shears(B b) noexcept{return leaves(b)||floor_plant(b)||b==Wall_Vine::block;}
inline constexpr bool soil(B plant,B ground) noexcept{
    const bool earth=ground==B::Dirt||ground==Soil_Blocks::coarse_dirt||ground==Soil_Blocks::podzol;
    if(dry_bush(plant))
        return earth||ground==B::Sand||ground==B::Red_Sand||ground==static_cast<B>(801)||
            (unsigned(ground)>=752u&&unsigned(ground)<=767u);
    return earth||ground==B::Grass||ground==B::Farmland||ground==B::Farmland_Wet||ground==B::Wild_Farmland;
}
}
