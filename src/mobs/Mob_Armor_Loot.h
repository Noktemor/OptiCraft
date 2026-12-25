#pragma once
#include "mobs/Mob_Equipment.h"
#include <algorithm>
#include <utility>
namespace Mob_Armor_Loot {
inline constexpr int threshold(int looting) noexcept {return 85+10*std::clamp(looting,0,3);}
template<class Roll,class Append>
void append(const Mob_Equipment& gear,bool player_credit,int looting,Roll&& roll,Append&& accept){
    if(!player_credit)return;
    for(std::size_t i=Mob_Equipment::first_armor;i<gear.slots.size();++i){
        const auto& old=gear.slots[i];
        if(old.is_empty()||(gear.recoverable_armor&(1u<<(i-Mob_Equipment::first_armor))))continue;
        const auto& props=get_block_props(old.type);
        if(props.armor_slot!=Armor_Slot(i-Mob_Equipment::first_armor+1)||props.armor_points<=0)continue;
        const int maximum=effective_max_durability(old);
        if(maximum<=0||old.damage<0||old.damage>=maximum)continue;
        if(roll(0,999)>=threshold(looting))continue;
        auto item=old;item.count=1;item.damage=std::max(old.damage,roll(0,maximum-1));
        accept(std::move(item));
    }
}
}
