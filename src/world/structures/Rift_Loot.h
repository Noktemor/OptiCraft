#pragma once

#include "world/blocks/Block_Entity.h"
#include "world/structures/Dungeon_Regions.h"
#include "world/structures/End_Ship.h"
#include "world/structures/End_City_Loot.h"

namespace Rift_Loot {
inline void fill(Block_Entity& chest,uint32_t seed,int x,int z,unsigned kind=1) {
    if (chest.type!=Block_Entity_Type::Chest || chest.slots.size()!=Block_Entity_Slots::chest) return;
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x726966746c6f6f74ull);
    h=Dungeon_Regions::mix(h^uint32_t(x));
    h=Dungeon_Regions::mix(h^uint32_t(z));
    const auto slot=[&](unsigned offset){return (h%Block_Entity_Slots::chest+offset)%Block_Entity_Slots::chest;};
    if(kind==End_Ship::hold_kind){
        // Guaranteed existing OptiCraft flight gear, plus the ordinary
        // treasure rolls. Append in spare slots without replacing treasure.
        End_City_Loot::fill(chest,seed,x,0,z);
        unsigned n=0;
        for(unsigned i=0;i<Block_Entity_Slots::chest&&n<2;++i){
            auto& dst=chest.slots[slot(i)];
            if(!dst.is_empty())continue;
            dst=n++==0?Item_Stack{Block_Types::Rift_Airfoil,1}
                      :Item_Stack{Block_Types::Wind_Capsule,4+int((h>>16u)%3u)};
        }
    } else if(kind==End_Ship::medicine_kind){
        chest.slots[slot(0)]={Block_Types::Healing_Draught,1};
        chest.slots[slot(7)]={Block_Types::Healing_Draught,1};
    } else if(kind==2) {
        // Rain shelter supply cache.
        chest.slots[slot(0)]=Item_Stack{Block_Types::Bread,4+int((h>>8u)%5u)};
        chest.slots[slot(7)]=Item_Stack{Block_Types::Iron_Ingot,2+int((h>>16u)%4u)};
        chest.slots[slot(14)]=Item_Stack{Block_Types::Wind_Capsule,2+int((h>>24u)%4u)};
        chest.slots[slot(21)]=Item_Stack{Block_Types::Torch,6};
    } else if(kind==3) {
        chest.slots[slot(0)]=Item_Stack{Block_Types::Cave_Crystal,3+int((h>>8u)%5u)};
        chest.slots[slot(7)]=Item_Stack{Block_Types::Rift_Crystal,4+int((h>>16u)%4u)};
        chest.slots[slot(14)]=Item_Stack{Block_Types::Glow_Shard,2+int((h>>24u)%4u)};
        chest.slots[slot(21)]=Item_Stack{Block_Types::Gold_Ingot,2};
    } else if(kind==4) {
        chest.slots[slot(0)]=Item_Stack{Block_Types::Rift_Airfoil,1};
        chest.slots[slot(7)]=Item_Stack{Block_Types::Wind_Capsule,7+int((h>>8u)%6u)};
        chest.slots[slot(14)]=Item_Stack{Block_Types::Rift_Crystal,2+int((h>>16u)%3u)};
        chest.slots[slot(21)]=Item_Stack{Block_Types::Feather,4};
        // Independent spare slot, no replacement of flight supplies.
        if((Dungeon_Regions::mix(h^0x6c69666563686172ull)&3u)==0u)
            chest.slots[slot(5)]=Item_Stack{k_life_charm_item,1};
    } else {
        chest.slots[slot(0)]=Item_Stack{(h&3u)==0u?Block_Types::Rift_Coffer:Block_Types::Rift_Airfoil,1};
        chest.slots[slot(7)]=Item_Stack{Block_Types::Wind_Capsule,4+int((h>>8u)%5u)};
        chest.slots[slot(14)]=Item_Stack{Block_Types::Rift_Crystal,2+int((h>>16u)%4u)};
        chest.slots[slot(21)]=Item_Stack{Block_Types::Gold_Ingot,1+int((h>>24u)%4u)};
    }
}
}
