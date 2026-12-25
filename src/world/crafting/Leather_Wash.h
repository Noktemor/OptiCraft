#pragma once
#include "entities/player/Inventory.h"
#include "world/logic/Cauldron_Logic.h"
namespace Leather_Wash {
// The selected item stays in the same slot; all of its fields except RGB are
// unchanged. World-level mutation must succeed before the no-throw clear.
template<class Edit> bool commit(Item_Stack& selected,uint8_t level,Edit&& edit){
    if(!selected.leather_color||!valid_leather_color(selected)||!leather_armor(selected.type)||
       level==0||level>Cauldron_Logic::water_full)return false;
    if(!edit(uint8_t(level-1)))return false;
    selected.leather_color=0;
    return true;
}
}
