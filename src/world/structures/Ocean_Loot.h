#ifndef OPTICRAFT_OCEAN_LOOT_H
#define OPTICRAFT_OCEAN_LOOT_H
#include "world/blocks/Block_Entity.h"
#include "world/structures/Dungeon_Regions.h"
#include <array>
#include <cstdint>

namespace Ocean_Loot {
inline void fill(Block_Entity& entity,uint32_t seed,int x,int y,int z){
    if(entity.type!=Block_Entity_Type::Chest || entity.slots.size()!=Block_Entity_Slots::chest)return;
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
}
}
#endif
