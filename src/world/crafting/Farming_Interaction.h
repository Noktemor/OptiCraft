#pragma once

#include "world/crafting/Crop_Manager.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "entities/items/Dropped_Item.h"
#include <functional>

namespace Farming_Interaction {
// Only on the simulation owner. The edit must not reenter inventory or item
// publication. Its result is authoritative: Ignored means no primary commit.
template<class Edit>
Crop_Manager::Compost_Result compost(int level, Block_Types held, Inventory& inventory,
                                     Dropped_Item_Manager& items, glm::ivec3 pos, Edit&& edit) {
    using Result = Crop_Manager::Compost_Result;
    if (inventory.get_mode() == Game_Mode::Creative || level == 7) return edit();
    if (level < 7) {
        return inventory.use_selected_after_commit(held, [&] { return edit() == Result::Fed; })
            ? Result::Fed : Result::Ignored;
    }
    if (level != 8) return Result::Ignored;
    // One unnamed item: locate its exact destination without allocating or
    // modifying inventory. Same order and stack equality as Inventory::insert.
    const Item_Stack reward{Block_Types::Bone_Meal, 1};
    const int limit = max_stack_for(reward.type);
    Item_Stack* matching = nullptr;
    Item_Stack* empty = nullptr;
    for (size_t i = 0; i < Inventory::k_panel_slot_count; ++i) {
        const size_t index = (i + Inventory::k_panel_hotbar_start) % Inventory::k_panel_slot_count;
        auto* slot = inventory.get_panel_slot_mutable(index);
        if (slot->is_empty()) { if (!empty) empty = slot; }
        else if (slot->count < limit && Item_Stack_Transfer::same(*slot, reward)) {
            matching = slot; break;
        }
    }
    auto* destination = matching ? matching : empty;
    std::function<void()> publish;
    if (!destination && !items.prepare_mob_drop(glm::vec3(pos) + glm::vec3(.5f,.35f,.5f), reward, publish))
        return Result::Ignored;
    if (edit() != Result::Collected) return Result::Ignored;
    // The successful composter reset is followed by a non-allocating commit.
    if (matching) ++matching->count;
    else if (destination) *destination = Item_Stack_Transfer::unnamed(reward, 1);
    else publish();
    return Result::Collected;
}
}
