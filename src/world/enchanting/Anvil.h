#pragma once
#include "world/enchanting/Enchanting.h"
#include <optional>
namespace Anvil {
struct Offer { Item_Stack result{}; int cost=0; int donor_count=0; };
inline bool target(const Item_Stack& s) {
    return s.count==1 && (s.type==Block_Types::Enchanted_Book || get_block_props(s.type).max_durability>0);
}
inline bool material(Block_Types t) {
    const auto& n=get_block_props(t).name;
    return t==Block_Types::Iron_Ingot || t==Block_Types::Gold_Ingot || t==Block_Types::Diamond || t==Block_Types::Leather || t==Block_Types::Cobblestone || n.ends_with(" Planks") || n=="White Wool";
}
inline bool matches_material(Block_Types item,Block_Types d) {
    if(!material(d)||get_block_props(item).max_durability<=0)return false;
    const auto& n=get_block_props(item).name;
    if(n.starts_with("Wooden "))return get_block_props(d).name.ends_with(" Planks");
    if(n.starts_with("Stone "))return d==Block_Types::Cobblestone;
    if(n.starts_with("Iron ")||item==Block_Types::Shears||item==Block_Types::Flint_And_Steel||item==Block_Types::Lighter)return d==Block_Types::Iron_Ingot;
    if(n.starts_with("Gold "))return d==Block_Types::Gold_Ingot;
    if(n.starts_with("Diamond "))return d==Block_Types::Diamond;
    if(n.starts_with("Leather "))return d==Block_Types::Leather;
    return item==Block_Types::Bow && get_block_props(d).name=="White Wool";
}
inline bool donor(const Item_Stack& s){return !s.is_empty() && (target(s)||material(s.type));}
inline Offer repair_offer(const Item_Stack& a,const Item_Stack& b) {
    if(target(a)&&!b.is_empty()&&matches_material(a.type,b.type)&&a.damage>0){
        const int step=std::max(1,get_block_props(a.type).max_durability/4);
        const int used=std::min({b.count,max_stack_for(b.type),a.damage/step+(a.damage%step!=0)});
        Offer o{a,used,used};o.result.damage=std::max(0,a.damage-used*step);return o;
    }
    if(!target(a)||!target(b)||(a.type!=b.type && b.type!=Block_Types::Enchanted_Book))return {};
    Offer o; o.result=a; bool changed=false;
    for(int i=0;i<7;++i){
        const auto k=static_cast<Enchanting::Kind>(i);
        const int l=Enchanting::level(a,k), r=Enchanting::level(b,k);
        if(r<=0 || !Enchanting::supports(k,a))continue;
        const int merged=std::min(Enchanting::maximum(k), l==r ? l+1 : std::max(l,r));
        if(Enchanting::apply(o.result,k,merged)){o.cost+=merged;changed=true;}
    }
    if(a.type==b.type && a.type!=Block_Types::Enchanted_Book){
        const int max=effective_max_durability(o.result);
        const int left=std::max(0,effective_max_durability(a)-std::max(0,a.damage));
        const int right=std::max(0,effective_max_durability(b)-std::max(0,b.damage));
        const int damage=std::max(0,max-left-right-get_block_props(a.type).max_durability/20);
        if(damage<a.damage){o.result.damage=damage;o.cost+=2;changed=true;}
    }
    if(!changed)return {};
    o.donor_count=1;
    return o;
}
inline Offer offer(const Item_Stack& a,const Item_Stack& b,const std::optional<std::string>& rename=std::nullopt){
    auto o=repair_offer(a,b);
    if(!target(a)||!rename)return o;
    const auto name=sanitize_item_name(*rename);
    if(name==a.custom_name)return o;
    if(o.result.is_empty())o.result=a;
    o.result.custom_name=name;++o.cost;
    return o;
}
}
