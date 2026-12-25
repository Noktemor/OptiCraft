#pragma once
#include "world/enchanting/Anvil.h"
#include <cstdint>
#include <optional>

namespace Craft_Repair {
// Ordinary durable items only. Unique expedition rewards retain their
// dedicated repair path at the anvil.
inline bool ordinary(Block_Types type) {
    using B=Block_Types;
    return type!=B::Moon_Mantle&&type!=B::Rift_Airfoil&&
        Block_Registry::get_instance().is_known(static_cast<Block_ID>(type))&&
        get_block_props(type).max_durability>0&&max_stack_for(type)==1;
}
template<class Grid> std::optional<Item_Stack> plan(const Grid& grid){
    const Item_Stack* first=nullptr;const Item_Stack* second=nullptr;
    for(const auto& item:grid){
        if(item.is_empty())continue;
        if(second||item.count!=1||!ordinary(item.type)||!Anvil::equipment_target(item)||
           item.damage<0||item.damage>=effective_max_durability(item))return {};
        if(!first)first=&item;
        else {if(item.type!=first->type)return {};second=&item;}
    }
    if(!first||!second||(!first->damage&&!second->damage))return {};
    const int base=get_block_props(first->type).max_durability;
    // Durability enchantment extends the physical maximum in OptiCraft.
    // Normalize both remaining fractions to base durability before removing
    // enchantments, so combining cannot mint extended durability points.
    const auto remaining=[&](const Item_Stack& s){
        const auto max=effective_max_durability(s);
        return int((int64_t(max-s.damage)*base)/max);
    };
    Item_Stack out{first->type,1};
    const auto total=int64_t(remaining(*first))+remaining(*second)+base/20;
    out.damage=base-int(std::clamp<int64_t>(total,1,base));
    if(first->leather_color==second->leather_color)out.leather_color=first->leather_color;
    // Craft repair discards beneficial magic, names and anvil work, but cannot
    // serve as a curse-removal loophole.
    for(auto curse:{Enchanting::Kind::Stone_Oath,Enchanting::Kind::Fading_Trace})
        Enchanting::commit_level(out,curse,std::max(Enchanting::level(*first,curse),Enchanting::level(*second,curse)));
    return out;
}
}
