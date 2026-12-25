#pragma once
#include "world/blocks/Banner_Rules.h"
#include "world/logic/Cauldron_Logic.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <new>
namespace Banner_Wash {
constexpr bool patterned(Block_Types type) noexcept {
    return Banner_Rules::is_banner(type)&&unsigned(type)>=Banner_Rules::first+Banner_Rules::colors;
}
// Plan the exact one-item transformation before consuming a water level.
// A single item stays selected. A stack is split into a compatible slot or
// empty slot, never overwritten or discarded when the inventory is full.
template<class Edit> bool commit(Inventory& inv,std::size_t index,uint8_t level,Edit&& edit){
    auto* source=inv.get_panel_slot_mutable(index);
    if(!source||source->is_empty()||!patterned(source->type)||source->count>64||
       level==0||level>Cauldron_Logic::water_full||
       !Item_Stack_Transfer::same(Item_Stack_Transfer::unnamed(*source,1),Item_Stack{source->type,1}))return false;
    Item_Stack result;
    try{result=*source;}catch(const std::bad_alloc&){return false;}
    result.type=Block_Types(Banner_Rules::first+(unsigned(source->type)-Banner_Rules::first)%Banner_Rules::colors);
    result.count=1;
    if(source->count==1){
        if(!edit(uint8_t(level-1)))return false;
        *source=std::move(result);return true;
    }
    Item_Stack* merge=nullptr;Item_Stack* empty=nullptr;
    for(std::size_t n=0;n<inv.get_panel_slot_count();++n){
        // Same priority as ordinary inventory admission: hotbar then storage.
        const auto i=(Inventory::k_panel_hotbar_start+n)%inv.get_panel_slot_count();
        auto* slot=inv.get_panel_slot_mutable(i);
        if(slot==source)continue;
        if(slot->is_empty()){if(!empty)empty=slot;}
        else if(!merge&&slot->count<max_stack_for(result.type)&&Item_Stack_Transfer::same(*slot,result))merge=slot;
    }
    if(!merge&&!empty)return false;
    if(!edit(uint8_t(level-1)))return false;
    --source->count;
    if(merge)++merge->count;else *empty=std::move(result);
    return true;
}
}
