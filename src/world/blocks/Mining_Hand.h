#pragma once
#include "entities/player/Inventory.h"
#include "entities/player/Item_Stack_Transfer.h"
namespace Mining_Hand {
// This snapshot belongs to a single uninterrupted mining action. Count and
// durability wear do not change the identity of a held item. Other stack
// data (including all enchant ranks, name and payload) use the inventory's
// one canonical comparison. Adjusting the saved scalar avoids allocations.
inline bool matches(Item_Stack& saved,const Item_Stack& live) noexcept {
    if(saved.is_empty()||live.is_empty())return saved.is_empty()&&live.is_empty();
    if(saved.type!=live.type)return false;
    if(get_block_props(live.type).max_durability>0)saved.damage=live.damage;
    return Item_Stack_Transfer::same(saved,live);
}
}
