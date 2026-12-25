#pragma once
#include "entities/hostile/Hostile_Kind.h"
#include "mobs/Mob_Equipment.h"
#include <algorithm>
namespace Hostile_Experience {
constexpr int base(Hostile_Kind k,bool young,unsigned slime)noexcept{
    switch(k){
    case Hostile_Kind::Zombie:return young?12:5;
    case Hostile_Kind::Skeleton:case Hostile_Kind::Spider:case Hostile_Kind::Witch:
    case Hostile_Kind::DuneWorn:case Hostile_Kind::RimeArcher:case Hostile_Kind::MineSpinner:return 5;
    case Hostile_Kind::Slime:return int(1u<<std::min(slime,2u));
    default:return -1;
    }
}
inline unsigned natural_gear(Hostile_Kind k,const Mob_Equipment* gear)noexcept{
    if(k!=Hostile_Kind::Zombie&&k!=Hostile_Kind::DuneWorn&&!skeleton_archer(k))return 0;
    // Skeleton's separate, always-present bow is not a second item slot.
    unsigned n=skeleton_archer(k)&&(!gear||gear->get(Mob_Equipment_Slot::MainHand).is_empty())?1u:0u;
    if(!gear)return n;
    if(!gear->recoverable_weapon&&!gear->get(Mob_Equipment_Slot::MainHand).is_empty())++n;
    if(!gear->get(Mob_Equipment_Slot::OffHand).is_empty())++n;
    for(size_t i=Mob_Equipment::first_armor;i<gear->slots.size();++i)
        if(!(gear->recoverable_armor&(1u<<(i-Mob_Equipment::first_armor)))&&!gear->slots[i].is_empty())++n;
    return n;
}
template<class Roll> int reward(Hostile_Kind k,bool young,unsigned slime,const Mob_Equipment* gear,bool credited,Roll&& roll){
    if(!credited)return 0;
    int xp=base(k,young,slime);if(xp<0)xp=roll(4,7); // original unique enemies keep their old balance
    const unsigned n=natural_gear(k,gear);
    for(unsigned i=0;i<n;++i)xp+=roll(1,3);
    return xp;
}
}
