#include "world/structures/Dungeon_Loot.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>

int main(){
    using B=Block_Types;
    using T=Block_Entity_Type;
    constexpr std::array kinds{Horse_Barding::iron,Horse_Barding::gilded,Horse_Barding::diamond};
    static_assert(kinds[0]==static_cast<B>(1234)&&kinds[1]==static_cast<B>(1235)&&kinds[2]==static_cast<B>(1236));
    auto tier_of=[&](B type){
        for(unsigned t=0;t<kinds.size();++t)if(type==kinds[t])return t;
        return static_cast<unsigned>(kinds.size());
    };

    // Captured on the unmodified Stage 91 table, including each slot index/type/count.
    constexpr uint64_t baseline=0xba94b552d4812752ull;
    uint64_t legacy_fingerprint=14695981039346656037ull;
    std::array<unsigned,3> tiers{};
    unsigned chests_with_barding=0;
    for(uint32_t i=0;i<16384;++i){
        const uint32_t seed=i*2654435761u;
        const int x=int(i)*137-1234567,y=int(i%317)-64,z=882317-int(i)*173;
        auto a=Block_Entity::make(T::Chest),b=a;
        Dungeon_Loot::fill(a,seed,x,y,z);
        Dungeon_Loot::fill(b,seed,x,y,z);
        unsigned barding_count=0;
        for(size_t j=0;j<a.slots.size();++j){
            const auto& s=a.slots[j];
            assert(s.type==b.slots[j].type&&s.count==b.slots[j].count);
            const unsigned tier=tier_of(s.type);
            const bool barding=tier<tiers.size();
            if(barding){assert(s.count==1&&s.damage==0);++tiers[tier];++barding_count;}
            const auto legacy_type=barding?B::Air:s.type;
            const auto legacy_count=barding?0:s.count;
            for(uint32_t v:{uint32_t(legacy_type),uint32_t(legacy_count)})
                legacy_fingerprint=(legacy_fingerprint^v)*1099511628211ull;
        }
        assert(barding_count<=1);
        chests_with_barding+=barding_count;
    }
    assert(legacy_fingerprint==baseline);
    assert(chests_with_barding>=3850&&chests_with_barding<=4340);
    assert(tiers[0]>=2100&&tiers[0]<=2750);
    assert(tiers[1]>=1000&&tiers[1]<=1450);
    assert(tiers[2]>=325&&tiers[2]<=510);

    auto full=Block_Entity::make(T::Chest);
    for(size_t i=0;i<full.slots.size();++i)full.slots[i]={B::Torch,int(i)+1};
    auto partial=Block_Entity::make(T::Chest);
    partial.slots[17]={B::Diamond,2};
    auto unrelated=Block_Entity::make(T::Signal_Chest);
    for(unsigned seed=0;seed<64;++seed){
        Dungeon_Loot::fill(full,seed,-10,48,40);
        Dungeon_Loot::fill(partial,seed,-10,48,40);
        Dungeon_Loot::fill(unrelated,seed,-10,48,40);
    }
    for(size_t i=0;i<full.slots.size();++i)
        assert(full.slots[i].type==B::Torch&&full.slots[i].count==int(i)+1);
    for(size_t i=0;i<partial.slots.size();++i)
        if(i==17)assert(partial.slots[i].type==B::Diamond&&partial.slots[i].count==2);
        else assert(partial.slots[i].is_empty());
    for(const auto& s:unrelated.slots)assert(s.is_empty());

    std::cout<<"Dungeon barding: "<<chests_with_barding<<"/16384 chests (iron "<<tiers[0]
             <<", gilded "<<tiers[1]<<", diamond "<<tiers[2]<<"); all legacy slots unchanged\n";
}
