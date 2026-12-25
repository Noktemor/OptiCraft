#pragma once
#include "world/blocks/Shield_Banner_Rules.h"
#include "world/enchanting/Enchanting.h"
#include "entities/items/Item_Name.h"
#include <optional>
namespace Anvil {
inline constexpr int survival_cost_limit=40;
inline constexpr int prior_work(uint8_t generation) noexcept {
    return (1 << std::min(generation,max_anvil_work))-1;
}
struct Offer {
    Item_Stack result{};
    int cost=0;
    int donor_count=0;
    bool rename_only=false;
    bool too_expensive() const noexcept { return cost>=survival_cost_limit; }
    bool payable(int level,bool creative) const noexcept {
        return !result.is_empty() && cost>0 && (creative||(!too_expensive()&&level>=cost));
    }
};
inline int64_t durability(const Item_Stack& s) {
    const int64_t base=get_block_props(s.type).max_durability;
    return base+base*s.enchant_durability/2;
}
inline bool equipment_target(const Item_Stack& s) {
    if (s.is_empty() || s.count!=1 || s.coffer || s.survey_id || s.book ||
        !Block_Registry::get_instance().is_known(static_cast<Block_ID>(s.type)) ||
        !valid_anvil_work(s) || !valid_leather_color(s) || !Enchanting::valid_attachment_ranks(s) ||
        !Enchanting::ranks_in_bounds(s)) return false;
    if (s.type==Block_Types::Mob_Name_Tag) {
        if (s.damage!=0) return false;
        if (Enchanting::has_rank_data(s)) return false;
        return true;
    }
    const int base=get_block_props(s.type).max_durability;
    if (s.type==Block_Types::Enchanted_Book) return s.damage==0;
    const int64_t maximum=durability(s);
    return base>0 && maximum<=INT32_MAX && s.damage>=0 && s.damage<=maximum;
}
// Plain stackable inputs may be labelled, never repaired or enchanted.
inline bool ordinary_stack_rename_target(const Item_Stack& s) { return Item_Name::ordinary_stack(s); }
inline bool target(const Item_Stack& s) {
    return equipment_target(s)||ordinary_stack_rename_target(s);
}
inline bool material(Block_Types t) {
    const auto& n=get_block_props(t).name;
    return t==Block_Types::Iron_Ingot || t==Block_Types::Gold_Ingot || t==Block_Types::Diamond || t==Block_Types::Leather || t==Block_Types::Rift_Crystal || t==Block_Types::Cobblestone || n.ends_with(" Planks") || n=="White Wool";
}
inline bool matches_material(Block_Types item,Block_Types d) {
    if(!material(d)||get_block_props(item).max_durability<=0)return false;
    if(item==Block_Types::Rift_Airfoil)return d==Block_Types::Rift_Crystal;
    const auto& n=get_block_props(item).name;
    if(Shield_Banner::shield(item)||n.starts_with("Wooden "))return get_block_props(d).name.ends_with(" Planks");
    if(n.starts_with("Stone "))return d==Block_Types::Cobblestone;
    if(n.starts_with("Iron ")||n.starts_with("Chainmail ")||item==Block_Types::Shears||item==Block_Types::Flint_And_Steel)return d==Block_Types::Iron_Ingot;
    if(n.starts_with("Gold "))return d==Block_Types::Gold_Ingot;
    if(n.starts_with("Diamond "))return d==Block_Types::Diamond;
    if(n.starts_with("Leather "))return d==Block_Types::Leather;
    return item==Block_Types::Bow && get_block_props(d).name=="White Wool";
}
inline bool donor(const Item_Stack& s){
    if (equipment_target(s)) return true;
    if (s.is_empty() || s.damage!=0 || s.book || s.coffer || s.survey_id ||
        s.anvil_work || s.leather_color || Enchanting::has_rank_data(s) ||
        !Block_Registry::get_instance().is_known(static_cast<Block_ID>(s.type))) return false;
    return material(s.type) && s.count<=max_stack_for(s.type);
}
inline Offer repair_offer(const Item_Stack& a,const Item_Stack& b) {
    if(equipment_target(a)&&donor(b)&&matches_material(a.type,b.type)&&a.damage>0){
        const int step=std::max(1,get_block_props(a.type).max_durability/4);
        const int used=std::min({b.count,max_stack_for(b.type),a.damage/step+(a.damage%step!=0)});
        Offer o{a,used,used};o.result.damage=static_cast<int>(std::max<int64_t>(0,static_cast<int64_t>(a.damage)-static_cast<int64_t>(used)*step));return o;
    }
    if(!equipment_target(a)||!equipment_target(b)||(!Shield_Banner::same_family(a.type,b.type) && b.type!=Block_Types::Enchanted_Book))return {};
    Offer o; o.result=a; bool changed=false;
    int conflict_cost=0;
    for(unsigned i=0;i<Enchanting::kind_count;++i){
        const auto k=static_cast<Enchanting::Kind>(i);
        const int l=Enchanting::level(a,k), r=Enchanting::level(b,k);
        if(r<=0)continue;
        if(Enchanting::conflicts(k,o.result)){++conflict_cost;continue;}
        if(!Enchanting::supports(k,o.result))continue;
        const int merged=std::min(Enchanting::maximum(k), l==r ? l+1 : std::max(l,r));
        if(Enchanting::apply(o.result,k,merged)){o.cost+=merged;changed=true;}
    }
    if(Shield_Banner::same_family(a.type,b.type) && a.type!=Block_Types::Enchanted_Book){
        const int64_t max=durability(o.result);
        if (max>INT32_MAX) return {};
        const int64_t left=std::max<int64_t>(0,durability(a)-a.damage);
        const int64_t right=std::max<int64_t>(0,durability(b)-b.damage);
        const int64_t bonus=int64_t(get_block_props(a.type).max_durability)*12/100;
        const int damage=static_cast<int>(std::max<int64_t>(0,max-left-right-bonus));
        if(damage<a.damage){o.result.damage=damage;o.cost+=2;changed=true;}
    }
    if(!changed || !equipment_target(o.result))return {};
    o.donor_count=1;
    o.cost+=conflict_cost;
    return o;
}
inline Offer offer(const Item_Stack& a,const Item_Stack& b,const std::optional<std::string>& rename=std::nullopt){
    if(ordinary_stack_rename_target(a)){
        // Only rename the original complete stack. A donor is not part of
        // this operation; even a valid repair material must be removed.
        if(!b.is_empty()||!rename)return {};
        auto name=sanitize_item_name(*rename);
        if(name==a.custom_name)return {};
        Offer o{a,1,0,true};
        o.result.custom_name=std::move(name);
        return o;
    }
    if (!equipment_target(a) || (!b.is_empty() && !donor(b))) return {};
    auto o=repair_offer(a,b);
    auto name=rename?sanitize_item_name(*rename):std::string{};
    const bool renamed=rename&&name!=a.custom_name;
    if(o.result.is_empty()) {
        if(!renamed)return {};
        // An unused donor neither disappears nor increases rename-only price.
        o.result=a;
        o.result.custom_name=std::move(name);
        o.cost=std::min(survival_cost_limit-1,1+prior_work(a.anvil_work));
        o.rename_only=true;
        return o;
    }
    if(renamed){o.result.custom_name=std::move(name);++o.cost;}
    o.cost+=prior_work(a.anvil_work)+prior_work(b.anvil_work);
    o.result.anvil_work=static_cast<uint8_t>(std::min<int>(max_anvil_work,1+std::max(a.anvil_work,b.anvil_work)));
    return o;
}
}
