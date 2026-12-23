#ifndef OPTICRAFT_OCEAN_LOOT_H
#define OPTICRAFT_OCEAN_LOOT_H
#include "world/blocks/Block_Entity.h"
#include "world/structures/Dungeon_Regions.h"
#include <array>
#include <cstdint>

namespace Ocean_Loot {
inline bool empty_chest(const Block_Entity& e){
    if(e.type!=Block_Entity_Type::Chest||e.slots.size()!=Block_Entity_Slots::chest)return false;
    for(const auto& stack:e.slots)if(!stack.is_empty())return false;
    return true;
}
inline void add_prismarine(Block_Entity& e,uint64_t h){
    using B=Block_Types;
    unsigned i=0;
    for(unsigned n=0;n<Block_Entity_Slots::chest&&i<2;++n){
        auto& slot=e.slots[(n+(h>>32u))%Block_Entity_Slots::chest];
        if(!slot.is_empty())continue;
        if(i==0)slot={B::Prismarine_Shard,4+int((h>>21u)%4u)};
        else slot={B::Prismarine_Crystals,5+int((h>>39u)%3u)};
        ++i;
    }
}
inline void fill_survey(Block_Entity& entity,uint32_t seed,int x,int y,int z){
    if(!empty_chest(entity))return;
    using B=Block_Types;
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x5345415355525645ull);
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));h=Dungeon_Regions::mix(h^uint32_t(z));
    const auto first=h%Block_Entity_Slots::chest;
    auto put=[&](unsigned i,B type,int n){entity.slots[(first+i*7)%Block_Entity_Slots::chest]=Item_Stack{type,n};};
    put(0,B::Wet_Sponge,1);
    put(1,B::Glow_Shard,1+int((h>>13)%3u));
    put(2,(h&1u)?B::Coral_Tube:B::Coral_Brain,2);
    put(3,B::Copper_Ingot,2+int((h>>28)%4u));
    add_prismarine(entity,h);
}
inline void fill_salvage(Block_Entity& entity){
    if(!empty_chest(entity))return;
    using B=Block_Types;
    // Supplies left in a work alcove, not a second lottery or a powerful new item.
    entity.slots[3]={B::Prismarine_Shard,8};
    entity.slots[7]={B::Prismarine_Crystals,6};
    entity.slots[12]={B::Wet_Sponge,2};
    entity.slots[18]={B::Potion_Breath_II,1};
    entity.slots[23]={B::Gold_Ingot,3};
}
inline void fill(Block_Entity& entity,uint32_t seed,int x,int y,int z){
    if(!empty_chest(entity))return;
    constexpr std::array<Block_Types,14> pool={
        Block_Types::Copper_Ingot,Block_Types::Gold_Ingot,Block_Types::Iron_Ingot,
        Block_Types::Lapis_Lazuli,Block_Types::Rare_Mineral,Block_Types::Diamond,
        Block_Types::Cave_Crystal,Block_Types::Rift_Crystal,Block_Types::Coral_Brain,
        Block_Types::Coral_Tube,Block_Types::Potion_Breath_II,Block_Types::Raw_Fish,
        Block_Types::Potion_Breath,Block_Types::Book};
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x4f4345414e4c4f4full);
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));
    h=Dungeon_Regions::mix(h^uint32_t(z));
    const int count=4+int(h%5u),start=int((h>>7)%Block_Entity_Slots::chest);
    for(int i=0;i<count;++i){
        h=Dungeon_Regions::mix(h);
        const auto t=pool[size_t(h%pool.size())];
        const bool rare=t==Block_Types::Diamond||t==Block_Types::Rift_Crystal||t==Block_Types::Rare_Mineral||t==Block_Types::Potion_Breath_II;
        entity.slots[size_t((start+i*7)%int(Block_Entity_Slots::chest))]=Item_Stack{t,rare?1:1+int((h>>19)%4u)};
    }
    // One reusable wet sponge added to an empty slot, never replacing loot.
    entity.slots[size_t((start+count*7)%int(Block_Entity_Slots::chest))]=Item_Stack{Block_Types::Wet_Sponge,1};
    add_prismarine(entity,h);
}
}
#endif
