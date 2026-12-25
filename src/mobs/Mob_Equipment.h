// Equipment data storage for anthropomorphic mobs only.
// Item_Stack is the same as the player's inventory; no parallel item IDs.
#ifndef OPTICRAFT_MOB_EQUIPMENT_H
#define OPTICRAFT_MOB_EQUIPMENT_H
#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include "entities/player/Inventory.h"
#include "entities/hostile/Zombie_Weapon.h"

enum class Mob_Equipment_Slot : uint8_t {
    MainHand = 0, OffHand, Helmet, Chestplate, Leggings, Boots, Count
};

struct Mob_Equipment {
    std::array<Item_Stack, static_cast<std::size_t>(Mob_Equipment_Slot::Count)> slots{};
    uint8_t recoverable_armor=0; // only gear admitted from a real physical item
    bool recoverable_weapon=false;
    static constexpr std::size_t first_armor=std::size_t(Mob_Equipment_Slot::Helmet);
    template<class Append> void for_each_recoverable_armor(Append&& append) const {
        for(std::size_t i=first_armor;i<slots.size();++i)
            if((recoverable_armor&(1u<<(i-first_armor)))&&!slots[i].is_empty())append(slots[i]);
    }
    const Item_Stack& get(Mob_Equipment_Slot slot) const { return slots[static_cast<std::size_t>(slot)]; }
    // A head covering absorbs this exposure pulse, including the pulse that
    // breaks it. Only a durable item wears; decoration is not consumable.
    bool absorb_sun_pulse() {
        auto& head=slots[first_armor];
        if(head.is_empty())return false;
        const int maximum=effective_max_durability(head);
        if(maximum>0){
            if(head.damage>=maximum-1){
                head={};
                recoverable_armor&=uint8_t(~1u);
            }else ++head.damage;
        }
        return true;
    }
    bool equip_armor_from(Item_Stack& source) {
        if(source.is_empty()||!valid_leather_color(source))return false;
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
    template<class Append> void for_each_recoverable_equipment(Append&& append)const{
        for_each_recoverable_armor(append);
        const auto& held=get(Mob_Equipment_Slot::MainHand);
        if(recoverable_weapon&&!held.is_empty())append(held);
    }
    static constexpr bool natural_upgrade_release(unsigned roll)noexcept{return roll<850u;}
    bool can_upgrade_armor(const Item_Stack& source)const{
        if(source.is_empty()||!valid_leather_color(source))return false;
        const auto slot=get_block_props(source.type).armor_slot;
        if(slot<Armor_Slot::Head||slot>Armor_Slot::Feet)return false;
        const auto i=first_armor+std::size_t(slot)-std::size_t(Armor_Slot::Head);
        const auto& current=slots[i];
        if(current.is_empty())return true;
        if(source.count!=1)return false;
        const int incoming=get_block_props(source.type).armor_points;
        const int worn=get_block_props(current.type).armor_points;
        if(incoming!=worn)return incoming>worn;
        if(source.enchant_protection!=current.enchant_protection)return source.enchant_protection>current.enchant_protection;
        return std::max(0,effective_max_durability(source)-source.damage)>
               std::max(0,effective_max_durability(current)-current.damage);
    }
    bool upgrade_armor_from(Item_Stack& source,bool release_natural=false){
        if(!can_upgrade_armor(source))return false;
        const auto slot=get_block_props(source.type).armor_slot;
        const auto i=first_armor+std::size_t(slot)-std::size_t(Armor_Slot::Head);
        auto& current=slots[i];
        if(current.is_empty())return equip_armor_from(source); // dispenser and first pickup stay unchanged
        auto item=source;
        static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
        Item_Stack previous;
        const auto bit=uint8_t(1u<<(i-first_armor));
        if((recoverable_armor&bit)||release_natural)previous=std::move(current);
        current=std::move(item);recoverable_armor|=bit;source=std::move(previous);return true;
    }
    bool can_equip_weapon(const Item_Stack& source)const{
        if(source.count!=1||!Zombie_Weapon::supported(source.type)||!valid_leather_color(source))return false;
        const auto& hand=get(Mob_Equipment_Slot::MainHand);
        if(hand.is_empty())return true;
        if(!Zombie_Weapon::supported(hand.type))return false;
        const float incoming=Zombie_Weapon::damage(0.f,source.type,source.enchant_sharpness);
        const float current=Zombie_Weapon::damage(0.f,hand.type,hand.enchant_sharpness);
        if(incoming!=current)return incoming>current;
        return std::max(0,effective_max_durability(source)-source.damage)>
               std::max(0,effective_max_durability(hand)-hand.damage);
    }
    bool equip_weapon_from(Item_Stack& source,bool release_natural=false){
        if(!can_equip_weapon(source))return false;
        auto& hand=slots[std::size_t(Mob_Equipment_Slot::MainHand)];
        auto item=source; // Prepare the only fallible copy before moving ownership.
        static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
        Item_Stack previous;
        // A recovered hand item must return to the very same physical drop slot.
        // The owner may optionally release its naturally generated equipment.
        if(!hand.is_empty()&&(recoverable_weapon||release_natural))previous=std::move(hand);
        hand=std::move(item);recoverable_weapon=true;source=std::move(previous);return true;
    }
    void set(Mob_Equipment_Slot slot, const Item_Stack& stack) {
        const auto i=static_cast<std::size_t>(slot);
        slots[i]=stack;
        if(i>=first_armor)recoverable_armor&=uint8_t(~(1u<<(i-first_armor)));
        if(slot==Mob_Equipment_Slot::MainHand)recoverable_weapon=false;
    }
};
#endif
