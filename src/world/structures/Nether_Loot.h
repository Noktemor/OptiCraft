#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/structures/Dungeon_Regions.h"
#include <array>
#include <cstdint>
namespace Nether_Loot {
inline void fill_waystation(Block_Entity& chest,uint32_t seed,int x,int y,int z){
    if(chest.type!=Block_Entity_Type::Chest||chest.slots.size()!=Block_Entity_Slots::chest)return;
    for(const auto& s:chest.slots)if(!s.is_empty())return;
    using B=Block_Types;
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x574159535441544eull);
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));h=Dungeon_Regions::mix(h^uint32_t(z));
    const auto first=h%Block_Entity_Slots::chest;
    auto put=[&](unsigned i,B type,int count){chest.slots[(first+i*5u)%Block_Entity_Slots::chest]={type,count};};
    put(0,B::Potion_Fireward,1);
    put(1,B::Obsidian,2+int((h>>13)%3u));
    put(2,B::Nether_Ember,1+int((h>>23)%2u));
    put(3,B::Cinder_Salt,1);
}
inline void fill(Block_Entity& chest,uint32_t seed,int x,int y,int z){
    if(chest.type!=Block_Entity_Type::Chest || chest.slots.size()!=Block_Entity_Slots::chest)return;
    constexpr std::array<Block_Types,12> pool={
        Block_Types::Gold_Ingot,Block_Types::Iron_Ingot,Block_Types::Nether_Quartz,
        Block_Types::Glow_Shard,Block_Types::Ancient_Alloy_Ore,Block_Types::Obsidian,
        Block_Types::Cave_Crystal,Block_Types::Diamond,Block_Types::Gold_Ingot,
        Block_Types::Nether_Ember,Block_Types::Potion_Fireward,Block_Types::Arrow
    };
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x4e4554484c4f4f54ull);
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));h=Dungeon_Regions::mix(h^uint32_t(z));
    const int count=3+int(h%5u),start=int((h>>16)%Block_Entity_Slots::chest);
    for(int i=0;i<count;++i){
        h=Dungeon_Regions::mix(h);
        const auto t=pool[size_t(h%pool.size())];
        const bool rare=t==Block_Types::Ancient_Alloy_Ore||t==Block_Types::Diamond||t==Block_Types::Potion_Fireward;
        chest.slots[size_t((start+i*5)%int(Block_Entity_Slots::chest))]=Item_Stack{t,rare?1:1+int((h>>20)%4u)};
    }
    // Keep this game's loot; add the historic 5/73 wart draw (2–4 checks).
    uint64_t plants=Dungeon_Regions::mix(h^0x6e65746865727774ull);
    const int rolls=2+int(plants%3u);
    for(int i=0;i<rolls;++i){
        plants=Dungeon_Regions::mix(plants);
        if(plants%73u<5u)chest.slots[(start+(count+i)*5)%Block_Entity_Slots::chest]=
            Item_Stack{Block_Types::Nether_Wart,3+int((plants>>16u)%5u)};
    }
}
}
