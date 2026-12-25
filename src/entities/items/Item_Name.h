#pragma once
#include "world/enchanting/Enchant_Catalog.h"

// The anvil and legacy text readers must agree which ordinary stacks may carry a label.
namespace Item_Name {
inline bool ordinary_stack(const Item_Stack& s) {
    const auto id=static_cast<Block_ID>(s.type);
    const auto& registry=Block_Registry::get_instance();
    if(s.is_empty()||s.type==Block_Types::Experience_Orb||!registry.is_known(id)||
       registry.is_reserved(id)||s.damage||s.anvil_work||s.leather_color||s.coffer||s.survey_id||
       s.book||Enchanting::has_rank_data(s))return false;
    const int limit=max_stack_for(s.type);
    return limit>1&&s.count<=limit;
}
}
