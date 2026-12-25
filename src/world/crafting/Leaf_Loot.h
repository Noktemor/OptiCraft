#pragma once
#include "world/crafting/Plant_Harvest.h"
#include <algorithm>

namespace Leaf_Loot {
using B=Block_Types;
inline constexpr B sapling(B b) noexcept{
    switch(b){
        case B::Oak_Leaf:return B::Oak_Sapling;
        case B::Birch_Leaves:return B::Birch_Sapling;
        case B::Spruce_Leaves:return B::Spruce_Sapling;
        case B::Jungle_Leaves:return B::Jungle_Sapling;
        case B::Acacia_Leaves:return B::Acacia_Sapling;
        case B::Slimewood_Leaves:return B::Slimewood_Sapling;
        case B::Beech_Leaves:return B::Beech_Sapling;
        case B::Redwood_Leaves:return B::Redwood_Sapling;
        case B::Mangrove_Leaves:return B::Mangrove_Sapling;
        case B::Willow_Leaves:return B::Willow_Sapling;
        case B::Skywood_Leaves:return B::Skywood_Sapling;
        case B::Glowwood_Leaves:return B::Glowwood_Sapling;
        case B::Baobab_Leaves:return B::Baobab_Sapling;
        case B::Palm_Leaves:return B::Palm_Sapling;
        case B::Cherry_Leaves:return B::Cherry_Sapling;
        case B::Aspen_Leaves:return B::Aspen_Sapling;
        default:return B::Air;
    }
}
inline constexpr unsigned sapling_denominator(B b,int fortune) noexcept{
    const int f=std::clamp(fortune,0,3);
    const int base=b==B::Jungle_Leaves?40:20;
    return static_cast<unsigned>(f?std::max(10,base-(2<<f)):base);
}
inline constexpr unsigned apple_denominator(int fortune) noexcept{
    const int f=std::clamp(fortune,0,3);
    return static_cast<unsigned>(f?std::max(40,200-(10<<f)):200);
}
// The caller owns its staged RNG/publication. No leaf block comes from
// ordinary break/decay; Silk Touch and shears take an exclusive path.
template<class Roll,class Emit>
void ordinary(B b,int fortune,Roll&& roll,Emit&& emit){
    const auto seed=sapling(b);if(seed==B::Air)return;
    if(roll(sapling_denominator(b,fortune))==0)emit(seed);
    if(roll(50)==0)emit(B::Stick);
    if(b==B::Oak_Leaf&&roll(apple_denominator(fortune))==0)emit(B::Apple);
}
}
