// Equipment data storage for anthropomorphic mobs only.
// Item_Stack is the same as the player's inventory; no parallel item IDs.
#ifndef OPTICRAFT_MOB_EQUIPMENT_H
#define OPTICRAFT_MOB_EQUIPMENT_H
#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include "entities/player/Inventory.h"

enum class Mob_Equipment_Slot : uint8_t {
    MainHand = 0, OffHand, Helmet, Chestplate, Leggings, Boots, Count
};

struct Mob_Equipment {
    std::array<Item_Stack, static_cast<std::size_t>(Mob_Equipment_Slot::Count)> slots{};
    uint8_t recoverable_armor=0; // only gear admitted from a real dispenser item
    static constexpr std::size_t first_armor=std::size_t(Mob_Equipment_Slot::Helmet);
    template<class Append> void for_each_recoverable_armor(Append&& append) const {
        for(std::size_t i=first_armor;i<slots.size();++i)
            if((recoverable_armor&(1u<<(i-first_armor)))&&!slots[i].is_empty())append(slots[i]);
    }
    const Item_Stack& get(Mob_Equipment_Slot slot) const { return slots[static_cast<std::size_t>(slot)]; }
    bool equip_armor_from(Item_Stack& source) {
        if(source.is_empty())return false;
        const auto kind=get_block_props(source.type).armor_slot;
        if(kind<Armor_Slot::Head||kind>Armor_Slot::Feet)return false;
        const auto i=std::size_t(Mob_Equipment_Slot::Helmet)+std::size_t(kind)-std::size_t(Armor_Slot::Head);
        if(!slots[i].is_empty())return false;
        auto item=source;
        item.count=1;
        static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
        slots[i]=std::move(item);
        recoverable_armor|=uint8_t(1u<<(i-first_armor));
        if(--source.count==0)source={};
        return true;
    }
    void set(Mob_Equipment_Slot slot, const Item_Stack& stack) {
        const auto i=static_cast<std::size_t>(slot);
        slots[i]=stack;
        if(i>=first_armor)recoverable_armor&=uint8_t(~(1u<<(i-first_armor)));
    }
};
#endif
