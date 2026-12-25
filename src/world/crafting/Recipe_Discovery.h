#pragma once
#include "world/crafting/Recipe_Discovery_Stock.h"
#include "world/crafting/Recipe_Knowledge.h"
#include "world/crafting/Workbench_Arrangement.h"

namespace Recipe_Discovery {
inline Stock capture(const Inventory& inv) {
    static_assert(max_types==Inventory::k_panel_slot_count+1+Inventory::k_armor_count+Inventory::k_craft_size+1);
    Stock stock;
    auto add=[&](const Item_Stack& s){if(!s.is_empty())stock.add(s.type,s.count);};
    inv.for_each_owned_stack(add);
    for(std::size_t i=0;i<Inventory::k_craft_size;++i)add(inv.get_craft_slot(i));
    add(inv.get_carried_stack());
    return stock;
}
// A recipe becomes known once its resource multiset can be covered, without
// spending anything. Reuse the arrangement solver's exact/tag precedence.
inline bool sufficient(const Recipe& recipe,const Stock& stock,const Recipe_Registry& registry) {
    using namespace Workbench_Arrangement::Detail;
    if(!valid_shape(recipe,registry))return false;
    const auto pattern=Recipe_Book::pattern(recipe);
    std::array<uint64_t,cells> edges{};
    std::array<uint8_t,max_types> capacity{};
    std::array<uint8_t,cells> from{};
    unsigned required=0;
    for(std::size_t i=0;i<stock.size;++i)capacity[i]=stock.entries[i].count;
    for(std::size_t n=0;n<pattern.size();++n) {
        const auto& need=pattern[n];
        if(need.item==Block_Types::Air&&need.tag<0)continue;
        ++required;
        for(std::size_t i=0;i<stock.size;++i)
            if(accepts(need,stock.entries[i].item,recipe,registry))edges[n]|=uint64_t{1}<<i;
        if(!edges[n])return false;
    }
    return required&&assign(edges,capacity,from);
}
inline unsigned discover(const Stock& stock,Recipe_Knowledge::Ledger& ledger,const Recipe_Registry& registry) {
    if(!ledger.available()||stock.size==0)return 0;
    unsigned count=0;
    for(const auto& recipe:registry.entries())
        if(!ledger.known(recipe.name)&&sufficient(recipe,stock,registry)&&ledger.learn(recipe.name))++count;
    return count;
}
}
