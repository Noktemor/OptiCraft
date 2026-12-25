#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/enchanting/Anvil.h"
#include "entities/effects/Status_Effects.h"
#include "world/enchanting/Melee_Specialty.h"
#include <cassert>
#include <cmath>
#include <iostream>

using B=Block_Types;
using K=Enchanting::Kind;
constexpr B sword=B(95), pick=B(92);
Block_Registry::Block_Registry(){
    m_properties.resize(1300);
    m_properties[unsigned(B::Enchanted_Book)].name="Enchanted Book";
    m_properties[unsigned(B::Book)].name="Book";
    m_properties[unsigned(sword)].name="Iron Sword";
    m_properties[unsigned(sword)].tool_type=Tool_Type::Sword;
    m_properties[unsigned(sword)].max_durability=250;
    m_properties[unsigned(pick)].name="Iron Pickaxe";
    m_properties[unsigned(pick)].tool_type=Tool_Type::Pickaxe;
    m_properties[unsigned(pick)].max_durability=250;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id<m_properties.size()?id:0);}
const Block_Properties& Block_Registry::get_properties(B t)const{return get_properties(static_cast<Block_ID>(t));}
bool Block_Registry::is_reserved(Block_ID)const{return false;}

int main(){
    using namespace Melee_Specialty;
    using H=Hostile_Kind;
    using F=Family;
    // Exact saved IDs, including the reserved slot, must not silently change.
    constexpr std::array by_id{
        F::Undead,F::Undead,F::Arthropod,F::Ordinary,F::Arthropod,F::Ordinary,F::Ordinary,F::Ordinary,
        F::Ordinary,F::Ordinary,F::Ordinary,F::Ordinary,F::Ordinary,F::Ordinary,F::Ordinary,F::Arthropod,
        F::Undead,F::Undead,F::Arthropod,F::Undead,F::Undead,F::Ordinary,
        F::Ordinary,F::Ordinary // Heathwatch Wisp and Guard retain ordinary damage taxonomy
    };
    static_assert(by_id.size()==unsigned(H::Count));
    for(unsigned i=0;i<by_id.size();++i)assert(family(H(i))==by_id[i]);
    assert(family(H::Count)==F::Ordinary&&family(H(-1))==F::Ordinary);
    assert(resident_family(true)==F::Undead&&resident_family(false)==F::Ordinary);
    unsigned cases=0;
    for(F f:{F::Ordinary,F::Undead,F::Arthropod})for(int d=-1;d<=6;++d)for(int c=-1;c<=6;++c)
        for(bool direct:{false,true}){
            const int selected=direct&&d>=0&&d<=5&&c>=0&&c<=5&&(!d||!c)?
                (f==F::Undead?d:f==F::Arthropod?c:0):0;
            const auto attack=choose(f,d,c,direct);
            assert(bool(attack)==bool(selected)&&attack.extra_damage()==2.5f*selected);
            assert(!attack.slow_seconds(false,true)&&!attack.slow_seconds(true,false));
            assert(attack.slow_seconds(true,true)==(selected&&f==F::Arthropod?.75f+.25f*selected:0.f));
            ++cases;
        }
    static_assert(unsigned(K::Dawn_Sigil)==24&&unsigned(K::Carapace_Breaker)==25);
    for(K k:{K::Dawn_Sigil,K::Carapace_Breaker}) {
        assert(Enchanting::maximum(k)==5&&!Enchanting::supports(k,{pick,1})&&!Enchanting::supports(k,{sword,2}));
        Item_Stack blade{sword,1};blade.damage=7;blade.custom_name="kept";
        auto plain=blade;
        Item_Stack book{B::Book,1};
        assert(Enchanting::apply(book,k,3)&&book.type==B::Enchanted_Book);
        assert(!for_swing(k==K::Dawn_Sigil?F::Undead:F::Arthropod,book,true));
        const auto offer=Anvil::offer(blade,book);
        assert(offer.cost==3&&offer.donor_count==1&&offer.result.damage==7&&offer.result.custom_name=="kept");
        assert(for_swing(k==K::Dawn_Sigil?F::Undead:F::Arthropod,offer.result,true).rank==3);
        assert(!for_swing(k==K::Dawn_Sigil?F::Arthropod:F::Undead,offer.result,true));
        assert(!for_swing(k==K::Dawn_Sigil?F::Undead:F::Arthropod,offer.result,false));
        const auto rows=Enchanting::rank_rows(offer.result);assert(rows&&rows->count==1);
        assert(Enchanting::restore_rank_rows(plain,std::span(rows->rows.data(),rows->count))&&
               Enchanting::same_ranks(plain,offer.result));
        assert(Enchanting::apply(plain,K::Looting,2)&&Enchanting::apply(plain,K::Blade_Ember,2)&&
               Enchanting::apply(plain,K::Wide_Swing,3)&&Enchanting::valid_registered_ranks(plain));
    }
    for(K left:{K::Sharpness,K::Dawn_Sigil,K::Carapace_Breaker})
        for(K right:{K::Sharpness,K::Dawn_Sigil,K::Carapace_Breaker}) {
            Item_Stack a{sword,1}, b{B::Book,1};
            assert(Enchanting::apply(a,left,2)&&Enchanting::apply(b,right,2));
            if(left==right){
                assert(Enchanting::level(Anvil::offer(a,b).result,left)==3);continue;
            }
            assert(!Enchanting::apply(a,right,2)&&Anvil::offer(a,b).result.is_empty());
            std::array<Enchanting::Rank_Row,2> contradictory{{
                {uint8_t(std::min(left,right)),2},{uint8_t(std::max(left,right)),2}
            }};
            Item_Stack empty{sword,1};assert(!Enchanting::restore_rank_rows(empty,contradictory)&&!Enchanting::has_rank_data(empty));
        }
    Status_Effects status;
    status.apply(Status_Effect::Slowness,9.f,0);
    status.apply(Status_Effect::Slowness,choose(F::Arthropod,0,2,true).slow_seconds(true,true),slow_amplifier);
    assert(status.amplifier(Status_Effect::Slowness)==3&&std::abs(status.speed_factor()-.2f)<.0001f);
    Status_Effects open;
    assert(open.deserialize(status.serialize())&&open.amplifier(Status_Effect::Slowness)==3);
    open.update(1.f);assert(open.amplifier(Status_Effect::Slowness)==3);
    open.update(.251f);assert(!open.has(Status_Effect::Slowness));
    std::cout<<"PASS "<<cases<<" bounded rank/credit cases, "<<by_id.size()<<" hostile IDs, reciprocal anvil rejection and Slow IV load/expiry\n";
}
