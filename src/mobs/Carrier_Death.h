#pragma once
#include "world/blocks/Block_Entity.h"
#include "entities/items/Dropped_Item.h"
#include <memory>
#include <new>
#include <stdexcept>

namespace Carrier_Death {
// The corpse owns the cargo until the UI has released it and the entire batch
// (including the attached chests) can be published on the simulation owner.
inline bool release(std::shared_ptr<Block_Entity>& cargo, const glm::vec3& position,
                    Dropped_Item_Manager& drops) {
    if (!cargo) return true;
    if (cargo.use_count() != 1) return false;
    if (cargo->slots.empty()) { cargo.reset(); return true; }
    try {
        std::vector<Item_Stack> loot;
        loot.reserve(cargo->slots.size()+1);
        for (const auto& stack : cargo->slots) if (!stack.is_empty()) loot.push_back(stack);
        loot.push_back({Block_Types::Chest, cargo->type==Block_Entity_Type::Pack_Llama?1:int(cargo->slots.size()/27)});
        std::function<void()> publish;
        if (!drops.prepare_mob_rewards(position,loot,0,publish)) return false;
        publish();
        cargo.reset();
        return true;
    } catch (const std::bad_alloc&) { return false; }
      catch (const std::length_error&) { return false; }
}
// Llama appearance and chest are one physical escrow on death.
inline bool release_llama(std::shared_ptr<Block_Entity>& cargo,Block_Types& carpet,const glm::vec3& position,Dropped_Item_Manager& drops){
    if(!cargo&&carpet==Block_Types::Air)return true;
    if(cargo&&cargo.use_count()!=1)return false;
    try{
        std::vector<Item_Stack> loot;
        loot.reserve((cargo?cargo->slots.size()+1:0)+1);
        if(cargo){for(const auto& item:cargo->slots)if(!item.is_empty())loot.push_back(item);loot.push_back({Block_Types::Chest,1});}
        if(carpet!=Block_Types::Air)loot.push_back({carpet,1});
        std::function<void()> publish;
        if(!drops.prepare_mob_rewards(position,loot,0,publish)||!publish)return false;
        publish();cargo.reset();carpet=Block_Types::Air;return true;
    }catch(const std::bad_alloc&){return false;}catch(const std::length_error&){return false;}
}
}
