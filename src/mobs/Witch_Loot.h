#pragma once
#include "mobs/Classic_Hostile_Loot.h"
#include "entities/hostile/Witch_Potion.h"
#include "entities/effects/Status_Effects.h"
#include <array>
namespace Witch_Loot {
using B=Block_Types;
// 1.12-style mutually exclusive rolls. Copper wire is the existing
// OptiCraft signal material; no guaranteed 1.21+ redstone bonus.
inline constexpr std::array<B,7> ingredients{B::Empty_Flask,B::Glowstone_Dust,B::Gunpowder,
    B::Copper_Wire,B::Spider_Eye,B::Sugar,B::Stick};
inline constexpr unsigned ingredient_index(unsigned weight)noexcept{return std::min(weight,6u);}
inline constexpr bool potion_drop(unsigned roll,int looting,bool player_credit,Witch_Potion::Kind drinking)noexcept{
    return player_credit&&drinking!=Witch_Potion::Kind::None&&roll<unsigned(850+100*std::clamp(looting,0,3));
}
inline B potion(Witch_Potion::Kind kind){
    using K=Witch_Potion::Kind;
    switch(kind){
        case K::Healing:return B::Healing_Draught;
        case K::Fire:return drink_variant(B::Potion_Fireward);
        case K::Water:return drink_variant(B::Potion_Breath);
        case K::Speed:return drink_variant(B::Potion_Speed);
        default:return B::Air;
    }
}
template<class Roll,class Emit> void append(Roll&& roll,Emit&& emit,int looting,bool player_credit,Witch_Potion::Kind drinking){
    const int tier=std::clamp(looting,0,3);
    std::array<int,ingredients.size()> counts{};
    const int draws=roll(1,3);
    for(int i=0;i<draws;++i){
        const auto index=ingredient_index(unsigned(roll(0,7)));
        counts[index]+=Classic_Hostile_Loot::count(roll,tier);
    }
    for(unsigned i=0;i<ingredients.size();++i)if(counts[i])emit(ingredients[i],counts[i]);
    if(player_credit&&drinking!=Witch_Potion::Kind::None&&potion_drop(unsigned(roll(0,9999)),tier,true,drinking))
        if(const auto b=potion(drinking);b!=B::Air)emit(b,1);
}
}
