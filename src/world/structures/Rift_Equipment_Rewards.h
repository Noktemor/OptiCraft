#pragma once

#include "world/blocks/Block_Entity.h"
#include "world/enchanting/Enchanting.h"
#include "world/structures/Dungeon_Regions.h"
#include <array>
#include <cstdint>
#include <optional>

namespace Rift_Equipment_Rewards {
using B=Block_Types;
using Kind=Enchanting::Kind;

// Existing natural city/ship loot IDs only.
inline constexpr std::optional<Kind> primary(B type) noexcept {
    switch(type){
        case B::Iron_Helmet: case B::Iron_Chestplate: case B::Iron_Leggings: case B::Iron_Boots:
        case B::Diamond_Helmet: case B::Diamond_Chestplate: case B::Diamond_Leggings: case B::Diamond_Boots:
            return Kind::Protection;
        case B(92): case B(97): case B(94): case B(99): return Kind::Efficiency; // picks/shovels
        case B(95): case B(100): return Kind::Sharpness; // iron/diamond sword
        default: return std::nullopt;
    }
}
inline bool enchanted(const Item_Stack& stack) {
    for(unsigned i=0;i<Enchanting::kind_count;++i)
        if(Enchanting::level(stack,static_cast<Kind>(i))!=0) return true;
    return false;
}

// Only called on a detached, freshly filled natural city or ship-hold chest,
// before it is inserted/saved. This is not a chest refill or migration API.
inline bool temper(Block_Entity& chest,uint32_t seed,int x,int y,int z){
    if(chest.type!=Block_Entity_Type::Chest||chest.slots.size()!=Block_Entity_Slots::chest) return false;
    std::array<std::size_t,Block_Entity_Slots::chest> candidates{};
    std::size_t size=0;
    for(std::size_t slot=0;slot<chest.slots.size();++slot){
        const auto& stack=chest.slots[slot];
        const auto kind=primary(stack.type);
        if(!kind) continue;
        // Preserve prior quality if the same chest is presented a second time.
        // Also leave pre-enchanted candidate gear unmodified, regardless of slot.
        if(enchanted(stack)) return false;
        if(stack.damage!=0||!stack.custom_name.empty()||stack.book||stack.coffer||stack.survey_id) continue;
        if(Enchanting::supports(*kind,stack)) candidates[size++]=slot;
    }
    if(!size) return false;

    auto hash=Dungeon_Regions::region_hash(seed,x,z,0x5249465454454d50ull^uint32_t(y));
    auto& stack=chest.slots[candidates[hash%size]];
    const Kind base=*primary(stack.type);
    hash=Dungeon_Regions::mix(hash);
    const bool durability_only=(hash&7u)==0u;
    const unsigned quality=(hash>>11u)%10u;
    const int rank=quality<4u?1:quality<8u?2:3;
    if(!Enchanting::apply(stack,durability_only?Kind::Unbreaking:base,rank)) return false;
    if(!durability_only&&((hash>>23u)&3u)==0u)
        Enchanting::apply(stack,Kind::Unbreaking,1+int((hash>>27u)&1u));
    return true;
}
}
