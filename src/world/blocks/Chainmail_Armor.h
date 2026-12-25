#pragma once
#include "mobs/Mob_Equipment.h"
#include <array>
#include <algorithm>
#include <cstdint>
#include <utility>

namespace Chainmail_Armor {
using B=Block_Types;
inline constexpr unsigned first=1332,last=1335;
inline constexpr bool is(B type) noexcept{return unsigned(type)>=first&&unsigned(type)<=last;}
inline constexpr std::array<const char*,4> labels{"item.chainmail_helmet","item.chainmail_chestplate","item.chainmail_leggings","item.chainmail_boots"};
inline constexpr B for_slot(Mob_Equipment_Slot slot) noexcept{
    auto i=unsigned(slot);
    return i>=unsigned(Mob_Equipment_Slot::Helmet)&&i<=unsigned(Mob_Equipment_Slot::Boots)?
        B(first+i-unsigned(Mob_Equipment_Slot::Helmet)):B::Air;
}
inline constexpr std::array<uint8_t,4> weave(int x,int y) noexcept {
    const int a=(x+2*((y/4)%2))%4,b=y%4;
    if((a==0||a==3)==(b==0||b==3))return {0,0,0,0};
    if(b==0||a==0)return {197,209,215,255};
    return {104,115,125,255};
}
inline constexpr int drop_threshold(int looting) noexcept{return 85+10*std::clamp(looting,0,3);}
template<class Roll,class Append>
void append_natural_loot(const Mob_Equipment& gear,bool player_credit,int looting,Roll&& roll,Append&& append){
    if(!player_credit)return;
    for(size_t i=Mob_Equipment::first_armor;i<gear.slots.size();++i){
        const auto& old=gear.slots[i];
        if(old.is_empty()||!is(old.type)||(gear.recoverable_armor&(1u<<(i-Mob_Equipment::first_armor))))continue;
        const auto maximum=get_block_props(old.type).max_durability;
        if(maximum<=0||old.damage>=maximum)continue;
        if(roll(0,999)>=drop_threshold(looting))continue;
        auto item=old;item.count=1;item.damage=std::max(old.damage,roll(0,maximum-1));
        append(std::move(item));
    }
}
}
