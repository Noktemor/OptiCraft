#ifndef OPTICRAFT_ENCHANTING_H
#define OPTICRAFT_ENCHANTING_H

// Data-driven tier limits.
// A shelf circle improves available offers without replacing the four tier limits.
#include <array>
#include <algorithm>
#include <cstdint>
#include <string>
#include <optional>
#include "world/enchanting/Enchant_Catalog.h"
#include "world/enchanting/Shelf_Circle.h"

namespace Enchanting {
    struct Tier {
        int max_power;
        int max_enchantment_level;
        std::array<int,3> required_xp;
    };
    inline constexpr std::array<Tier,4> tiers{{
        {12, 2, {1,5,10}}, {22, 3, {5,12,20}}, {32, 4, {10,20,30}}, {45, 5, {15,30,40}}
    }};
    inline int tier_of(Block_Types block) {
        switch (block) {
            case Block_Types::Enchanting_Table_I: return 1;
            // Higher table tiers.
            case Block_Types::Enchanting_Table_II: return 2;
            case Block_Types::Enchanting_Table_III: return 3;
            case Block_Types::Enchanting_Table_IV: return 4;
            default: return 0;
        }
    }
    inline bool apply(Item_Stack& item, Kind kind, int desired) {
        if (!supports(kind,item) || desired <= 0) return false;
        const int lvl = std::min(desired, maximum(kind));
        if (level(item,kind) >= lvl) return false;
        commit_level(item,kind,lvl);
        return true;
    }
    struct Offer {
        Kind kind = Kind::Unbreaking;
        int level = 0;
        int required_level = 0;
        int xp_cost = 0;
        int lapis_cost = 0;
        bool available = false;
        bool operator==(const Offer&) const = default;
    };
    // Stable offers within the same session and item. Purchases reroll via session seed.
    inline std::array<Offer,3> offers(const Item_Stack& item, int table_tier, uint32_t seed,
                                     Shelf_Circle::Snapshot shelves={}) {
        std::array<Offer,3> out{};
        if (table_tier < 1 || table_tier > 4) return out;
        const Tier& t = tiers[static_cast<size_t>(table_tier-1)];
        std::array<Kind,kind_count> choices{};
        size_t count=0;
        for (unsigned i=0;i<kind_count;++i) {
            const Kind kind = static_cast<Kind>(i);
            if(!catalog[i].table)continue; // preserve original seeded candidate order
            if (supports(kind,item) && level(item,kind)<std::min(maximum(kind),t.max_enchantment_level)) choices[count++]=kind;
        }
        if (count==0) return out;
        uint32_t state = seed ^ (static_cast<uint32_t>(item.type)*2654435761u) ^
                         (static_cast<uint32_t>(item.damage)*40503u);
        if (!state) state=0x9e3779b9u;
        auto next = [&]() {state ^= state << 13;state ^= state >> 17;state ^= state << 5;return state;};
        for (int i=0;i<3;++i) {
            Offer& o=out[static_cast<size_t>(i)];
            o.kind=choices[next()%count];
            o.required_level=std::max(i+1,t.required_xp[static_cast<size_t>(i)]-shelves.requirement_discount());
            o.xp_cost=i+1; o.lapis_cost=i+1;
            const int bare_power=std::max(1,t.max_enchantment_level-2+i+static_cast<int>(next()%2));
            const int power=std::min(t.max_enchantment_level,bare_power+shelves.rank_bonus());
            o.level=std::min(maximum(o.kind),power);
            if (level(item,o.kind)>=o.level) o.level=std::min({maximum(o.kind),t.max_enchantment_level,level(item,o.kind)+1});
            o.available=level(item,o.kind)<o.level;
            // Prefer distinct enchantments when the item has several candidates.
            for (int tries=0;tries<static_cast<int>(count) && count>static_cast<size_t>(i);++tries) {
                bool duplicate=false;
                for (int j=0;j<i;++j) if(out[static_cast<size_t>(j)].kind==o.kind) duplicate=true;
                if (!duplicate) break;
                o.kind=choices[next()%count];
                o.level=std::min(maximum(o.kind),power);
                if (level(item,o.kind)>=o.level) o.level=std::min({maximum(o.kind),t.max_enchantment_level,level(item,o.kind)+1});
                o.available=level(item,o.kind)<o.level;
            }
        }
        return out;
    }
    inline bool affordable(const Offer& option, const Item_Stack& lapis, int player_level, bool creative) noexcept {
        return option.available && (creative ||
            (player_level >= option.required_level && player_level >= option.xp_cost &&
             lapis.type == Block_Types::Lapis_Lazuli && lapis.count >= option.lapis_cost));
    }

    // Владелец симуляции: проверяем актуальное предложение и оплату, затем
    // фиксируем только скалярные поля. Не вызываем UI, звук или аллокаторы после списания.
    inline std::optional<Offer> purchase(Item_Stack& item, Item_Stack& lapis, Inventory& inventory,
                                         int tier, uint32_t& seed, int index,
                                         uint32_t expected_seed, const Offer& expected_offer,
                                         Shelf_Circle::Snapshot shown_shelves={},
                                         Shelf_Circle::Snapshot current_shelves={}) {
        if (&item == &lapis || index < 0 || index >= 3 || seed != expected_seed || shown_shelves!=current_shelves) return std::nullopt;
        const auto option = offers(item,tier,seed,current_shelves)[static_cast<size_t>(index)];
        const bool creative = inventory.get_mode() == Game_Mode::Creative;
        if (option != expected_offer || !affordable(option,lapis,inventory.xp_level(),creative)) return std::nullopt;
        if (!creative) {
            if (!inventory.spend_levels(option.xp_cost)) return std::nullopt;
            lapis.count -= option.lapis_cost;
            if (lapis.count == 0) lapis = Item_Stack{};
        }
        commit_level(item,option.kind,option.level);
        seed = seed * 1664525u + 1013904223u;
        return option;
    }
}
#endif
