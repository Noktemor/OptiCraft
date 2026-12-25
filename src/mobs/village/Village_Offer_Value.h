#pragma once
#include "mobs/village/Village_Rules.h"
#include "world/enchanting/Enchant_Catalog.h"
#include "world/crafting/Leather_Dye.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
namespace Village {
struct Offer_Value {
    Offer offer;
    Item_Stack output;
    Block_Types extra_cost=Block_Types::Air;
    int extra_count=0;
};
// The catalogue is stable per resident, including item modifiers. Draws are
// derived from a key rather than rerolled by opening the panel.
inline Offer_Value offer_value(Profession profession,unsigned slot,uint64_t key) noexcept {
    auto o=offer_at(profession,slot,key);
    Offer_Value value{o,Item_Stack{static_cast<Block_Types>(o.result),o.result_count},Block_Types(o.extra_cost),o.extra_count};
    uint64_t seed=trade_mix(key^(uint64_t(slot)<<40));
    const auto draw=[&](unsigned n)noexcept{seed=trade_mix(seed);return n?unsigned(seed%n):0u;};
    if(o.modifier==Offer_Modifier::Book){
        const auto& def=Enchanting::catalog[draw(Enchanting::catalog.size())];
        const int rank=1+int(draw(def.maximum));
        Enchanting::set_rank_unchecked(value.output,def,rank);
        // Additional trade cost for a random rank, doubled for treasure
        // enchantments represented by the original non-table catalog entries.
        const int cost=2+int(draw(5+10*rank))+3*rank;
        value.offer.cost_count=std::clamp(o.cost_count+cost*(def.table?1:2),1,64);
    }else if(o.modifier==Offer_Modifier::Equipment){
        const unsigned budget=o.modifier_min+draw(unsigned(o.modifier_max-o.modifier_min)+1);
        std::array<const Enchanting::Definition*,Enchanting::kind_count> candidates{};
        unsigned n=0;
        for(const auto& def:Enchanting::catalog)if(def.table&&Enchanting::eligible(value.output,def.eligible))candidates[n++]=&def;
        if(n){
            const auto& def=*candidates[draw(n)];
            const int cap=std::min(def.maximum,std::max(1,int(budget/5)));
            Enchanting::set_rank_unchecked(value.output,def,1+int(draw(cap)));
        }
        // The original enchant catalog has different ranks, but the level
        // budget and coin surcharge are the referenced trade's values.
        value.offer.cost_count=std::clamp(o.cost_count+int(budget),1,64);
    }else if(o.modifier==Offer_Modifier::Dye){
        if(leather_armor(value.output.type)){
            const unsigned n=1+(draw(4)<3)+(draw(4)<3);
            Leather_Dye::RGB sum{};unsigned bright=0;
            for(unsigned i=0;i<n;++i){
                const auto c=Leather_Dye::palette[draw(16)];bright+=std::max({c[0],c[1],c[2]});
                for(unsigned k=0;k<3;++k)sum[k]+=c[k];
            }
            const unsigned max=std::max({sum[0],sum[1],sum[2]});
            if(max){Leather_Dye::RGB mixed{};for(unsigned k=0;k<3;++k)mixed[k]=(sum[k]*bright+max*n/2)/(max*n);value.output.leather_color=Leather_Dye::pack(mixed);}
        }
    }else if(o.modifier==Offer_Modifier::Tipped){
        std::array<Block_Types,64> options{};unsigned n=0;
        for(unsigned id=1024;id<=1275;++id)if(Arrow_Ammo::tipped(Block_Types(id))&&n<options.size())options[n++]=Block_Types(id);
        if(n){const auto type=options[draw(n)];value.output.type=type;value.offer.result=uint16_t(type);}
    }
    return value;
}
}
