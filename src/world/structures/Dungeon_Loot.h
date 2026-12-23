#ifndef OPTICRAFT_DUNGEON_LOOT_H
#define OPTICRAFT_DUNGEON_LOOT_H
#include "world/blocks/Block_Entity.h"
#include "entities/animals/Horse_Barding.h"
#include "world/structures/Dungeon_Regions.h"
#include <array>
#include <cstdint>

// Лут вычисляется только при первом открытии созданного миром сундука.
// После записи Block_Entity содержимое полностью принадлежит игроку и больше не генерируется.
namespace Dungeon_Loot {
inline void fill(Block_Entity& e,uint32_t seed,int x,int y,int z){
    if(e.type!=Block_Entity_Type::Chest || e.slots.size()!=Block_Entity_Slots::chest)return;
    // Never regenerate a chest whose contents already belong to the player.
    for(const auto& slot:e.slots)if(!slot.is_empty())return;
    constexpr std::array<Block_Types,11> pool={
        Block_Types::Iron_Ingot,Block_Types::Gold_Ingot,Block_Types::Copper_Ingot,
        Block_Types::Bread,Block_Types::Arrow,Block_Types::Bone,Block_Types::Wheat_Seeds,
        Block_Types::Torch,Block_Types::Potato,Block_Types::Bone_Meal,Block_Types::Diamond
    };
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0xa73e8fc17ull);
    h=Dungeon_Regions::mix(h^uint32_t(x));
    h=Dungeon_Regions::mix(h^uint32_t(y));
    h=Dungeon_Regions::mix(h^uint32_t(z));
    // Roll separately: adding a disc never changes any ordinary loot slots.
    const uint64_t disc_roll=Dungeon_Regions::mix(h^0x646973635f6c6f6full);
    const uint64_t barding_roll=Dungeon_Regions::mix(h^0x62617264696e675full);
    const int count=3+int(h%5);
    const int slot_start=int((h>>9)%Block_Entity_Slots::chest);
    for(int i=0;i<count;++i){
        h=Dungeon_Regions::mix(h);
        const int index=(slot_start+i*7)%int(Block_Entity_Slots::chest);
        const unsigned choice=unsigned(h%100);
        const auto item=pool[choice<2?10:(choice<40?unsigned(h%3):unsigned(3+h%7))];
        const int qty=item==Block_Types::Diamond?1:1+int((h>>17)%4);
        e.slots[index]=Item_Stack{item,qty};
    }
    const uint64_t tag_roll=Dungeon_Regions::mix(h^0x7461675f6c6f6f74ull);
    if((tag_roll&3u)==0u){
        // A separate free slot even when the same chest contains a disc.
        const auto slot=(slot_start+(count+1)*7)%int(Block_Entity_Slots::chest);
        e.slots[slot]=Item_Stack{Block_Types::Mob_Name_Tag,1};
    }
    // Seed loot uses a separate spare slot, leaving existing rolls unchanged.
    const uint64_t beet_roll=Dungeon_Regions::mix(h^0x6265657464736565ull);
    if(beet_roll%5u==0u){
        const auto slot=(slot_start+(count+2)*7)%int(Block_Entity_Slots::chest);
        e.slots[slot]=Item_Stack{Block_Types::Beetroot_Seeds,2+int((beet_roll>>12u)%3u)};
    }
    if((disc_roll&3u)==0u){
        constexpr std::array discs={Block_Types::Dawn_Disc,Block_Types::Rift_Disc,Block_Types::Cinder_Disc};
        // Use the next slot in the same coprime walk; all 3–7 preceding slots are distinct.
        const auto slot=(slot_start+count*7)%int(Block_Entity_Slots::chest);
        e.slots[slot]=Item_Stack{discs[(disc_roll>>8u)%discs.size()],1};
    }

    // 1 in 4 chests; an independent tier draw gives iron 60%, gilded 30% and diamond 10%.
    // Insert only after all legacy rolls, and never overwrite an occupied slot.
    if((barding_roll&3u)==0u){
        const auto tier=(barding_roll>>8u)%10u;
        const auto item=tier<6 ? Horse_Barding::iron : tier<9 ? Horse_Barding::gilded : Horse_Barding::diamond;
        const size_t first=(barding_roll>>24u)%e.slots.size();
        for(size_t i=0;i<e.slots.size();++i){
            auto& slot=e.slots[(first+i)%e.slots.size()];
            if(slot.is_empty()){
                slot={item,1};
                break;
            }
        }
    }
}
}
#endif
