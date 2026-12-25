#pragma once
#include "entities/items/Dropped_Item.h"
#include <span>
#include <vector>
#include <functional>
#include <new>

// An entity's collectible shell is generated loot; physically held items
// are an existing owner transfer. Neither can be published before removal.
namespace Entity_Recovery {
inline bool prepare(Dropped_Item_Manager& drops,const glm::vec3& at,Block_Types body,
                    std::span<const Item_Stack> owned,bool drop_body,std::function<void()>& publish) {
    try {
        std::vector<Item_Stack> stacks;
        const bool have_body=drop_body&&body!=Block_Types::Air;
        bool have_owned=false;
        for(const auto& item:owned)if(!item.is_empty()){have_owned=true;break;}
        if(!have_body&&!have_owned){publish=[]{};return true;}
        if(have_body&&!have_owned)return drops.prepare_mob_drop(at,{body,1},publish);
        stacks.reserve(owned.size()+unsigned(have_body));
        if(have_body)stacks.push_back({body,1});
        for(const auto& item:owned)if(!item.is_empty())stacks.push_back(item);
        return drops.prepare_mob_rewards(at,stacks,0,publish);
    }catch(const std::bad_alloc&){return false;}
}
}
