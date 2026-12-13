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
        loot.push_back({Block_Types::Chest, int(cargo->slots.size()/27)});
        std::function<void()> publish;
        if (!drops.prepare_mob_rewards(position,loot,0,publish)) return false;
        publish();
        cargo.reset();
        return true;
    } catch (const std::bad_alloc&) { return false; }
      catch (const std::length_error&) { return false; }
}
}
