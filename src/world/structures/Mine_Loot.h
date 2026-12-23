#ifndef OPTICRAFT_MINE_LOOT_H
#define OPTICRAFT_MINE_LOOT_H
#include "world/blocks/Block_Entity.h"
#include "world/structures/Dungeon_Regions.h"
#include <array>
#include <cstdint>

// Independent loot table for abandoned underground galleries. The inventory
// is created once and persisted by the existing Block_Entity_Store.
namespace Mine_Loot {
inline void fill(Block_Entity& entity,uint32_t seed,int x,int y,int z){
    if(entity.type!=Block_Entity_Type::Chest || entity.slots.size()!=Block_Entity_Slots::chest)return;
    constexpr std::array<Block_Types,12> pool={
        Block_Types::Coal,Block_Types::Iron_Ingot,Block_Types::Copper_Ingot,
        Block_Types::Gold_Ingot,Block_Types::Torch,Block_Types::Bread,
        Block_Types::Stone,Block_Types::Spruce_Log,Block_Types::Spruce_Planks,
        Block_Types::Arrow,Block_Types::Rare_Mineral,Block_Types::Mine_Rail
    };
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x4d494e454c4f4f54ull);
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));h=Dungeon_Regions::mix(h^uint32_t(z));
    const int count=3+int(h%5u);
    const int start=int((h>>8)%Block_Entity_Slots::chest);
    for(int i=0;i<count;++i){
        h=Dungeon_Regions::mix(h);
        const auto type=pool[std::size_t(h%pool.size())];
        const int quantity=type==Block_Types::Rare_Mineral?1:1+int((h>>15)%6u);
        entity.slots[std::size_t((start+i*7)%int(Block_Entity_Slots::chest))]=Item_Stack{type,quantity};
    }
    // Java 1.12.2's supply pool makes 2–4 independent weighted draws.
    // Each crop seed is weight 10 in an 83-weight pool and comes in stacks of
    // 2–4. Non-seed draws are left to OptiCraft's own supply table above.
    constexpr std::array<Block_Types,3> seeds{Block_Types::Melon_Seeds,
        Block_Types::Pumpkin_Seeds,Block_Types::Beetroot_Seeds};
    uint64_t crops=Dungeon_Regions::mix(h^0x6d696e6553656564ull);
    const int rolls=2+int(crops%3u);
    for(int i=0;i<rolls;++i){
        crops=Dungeon_Regions::mix(crops);
        const unsigned pick=unsigned(crops%83u);
        if(pick<30u)entity.slots[(start+(count+i)*7)%Block_Entity_Slots::chest]=
            Item_Stack{seeds[pick/10u],2+int((crops>>16u)%3u)};
    }
}
}
#endif
