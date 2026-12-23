#pragma once

#include "world/blocks/Block_Entity.h"
#include "world/structures/Dungeon_Regions.h"
#include <array>

namespace End_City_Loot {
using B=Block_Types;
struct Entry { B type; unsigned weight,lo,hi; };
// Subset of the Java 1.12.2 treasure table. Horse equipment and random
// enchantments are not synthesized here; numbers for entries retained match it.
inline constexpr std::array<Entry,19> entries{{
    {B::Diamond,5,2,7},{B::Iron_Ingot,10,4,8},{B::Gold_Ingot,15,2,7},
    {B::Emerald,2,2,6},{B::Beetroot_Seeds,5,1,10},
    {B(100),3,1,1},{B::Diamond_Boots,3,1,1},{B::Diamond_Chestplate,3,1,1},
    {B::Diamond_Leggings,3,1,1},{B::Diamond_Helmet,3,1,1},{B(97),3,1,1},{B(99),3,1,1},
    {B(95),3,1,1},{B::Iron_Boots,3,1,1},{B::Iron_Chestplate,3,1,1},
    {B::Iron_Leggings,3,1,1},{B::Iron_Helmet,3,1,1},{B(92),3,1,1},{B(94),3,1,1}
}};
inline void fill(Block_Entity& e,uint32_t seed,int x,int y,int z){
    if(e.type!=Block_Entity_Type::Chest||e.slots.size()!=Block_Entity_Slots::chest)return;
    for(const auto& stack:e.slots)if(!stack.is_empty())return;
    auto h=Dungeon_Regions::region_hash(seed,x,z,0x4349545954524541ull^uint32_t(y));
    unsigned total=0;for(const auto& entry:entries)total+=entry.weight;
    const unsigned rolls=2+unsigned(h%5u),start=unsigned((h>>11)%e.slots.size());
    for(unsigned n=0;n<rolls;++n){
        h=Dungeon_Regions::mix(h);
        unsigned k=unsigned(h%total);
        for(const auto& entry:entries) {
            if(k>=entry.weight){k-=entry.weight;continue;}
            e.slots[(start+7*n)%e.slots.size()]={entry.type,int(entry.lo+((h>>29)%(entry.hi-entry.lo+1)))};
            break;
        }
    }
}
}
