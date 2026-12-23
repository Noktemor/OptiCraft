// Compare 'baseline' output from Stage126 and Stage127 byte for byte.
// Standalone compile against production Status_Effects.cpp with -DOC_MATRIX_STUB_BLOCKS.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/crafting/Infusion.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include <cassert>
#include <iostream>
#include <sstream>
#include <string_view>
#include <bit>
using B=Block_Types;
using E=Status_Effect;
constexpr B drinks[]{B::Healing_Draught,B::Healing_Draught_II,B::Harming_Draught,B::Harming_Draught_II};
constexpr B splashes[]{B::Healing_Splash,B::Healing_Splash_II,B::Harming_Splash,B::Harming_Splash_II};
static bool changed(B b){for(auto s:splashes)if(b==s)return true;return false;}
#ifdef OC_MATRIX_STUB_BLOCKS
Block_Registry::Block_Registry(){m_properties.resize(1300);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}
#endif
static void cmp(){
    auto word=[](unsigned v){std::cout.put(char(v&255));std::cout.put(char((v>>8)&255));};
    for(unsigned i=0;i<=1267;i++){
        const B item=B(i); auto p=potion_of(item); word(bool(p));if(p){word(unsigned(p->effect));word(p->amplifier);
            auto b=std::bit_cast<uint32_t>(p->duration);word(b);word(b>>16);}
        word(is_drinkable(item));word(is_extended_potion(item));word(Arrow_Ammo::tipped(item));
        word(unsigned(drink_variant(item)));word(unsigned(splash_variant(item)));word(unsigned(extended_variant(item)));
        if(!changed(item))word(unsigned(lingering_variant(item)));
        word(unsigned(Arrow_Ammo::tipped_from(item)));
        for(unsigned j=0;j<=1267;j++){
            const B reagent=B(j);
            word(unsigned(Infusion::result(item,reagent)));
            if(!changed(item)||reagent!=B::Rift_Mist_Flask)word(unsigned(Infusion::batch_result(item,reagent)));
        }
    }
}
static void check(std::optional<Potion_Info> p,unsigned i){
    assert(p&&p->instant()&&p->duration==0.f&&p->amplifier==int(i%2));
    assert(p->effect==(i<2?E::Instant_Health:E::Instant_Damage));
}
#ifdef OC_STAGE127_INSTANT_CLOUD
static void cloud(unsigned i){
    const auto potion=potion_of(B(1268+i)).value();
    Lingering_Potion::Cloud c{{12.5f,64.1f,8.5f},potion};
    const glm::vec3 feet{12.5f,64.f,8.5f};
    const auto open=[](glm::vec3,glm::vec3){return true;};
    const auto wall=[](glm::vec3,glm::vec3){return false;};
    Status_Effects a,b,player;
    assert(Lingering_Potion::valid(c));
    for(unsigned age=1;age<=10;++age)assert(c.advance()==(age==10));
    unsigned calls=0;int last=0;
    const auto hp=[&](int delta){++calls;last=delta;return true;};
    const int radius=c.radius_milli;
    assert(!c.apply_instant(feet,1.8f,a,false,false,wall,hp)&&!calls&&c.radius_milli==radius);
    assert(c.apply_instant(feet,1.8f,a,false,false,open,hp));
    assert(calls==1&&last==instant_health_delta(potion,false,.5f)&&c.radius_milli==radius-500);
    assert(!c.apply_instant(feet,1.8f,a,false,false,open,hp)&&calls==1);
    assert(c.apply_instant(feet,1.8f,b,false,true,open,hp));
    assert(calls==2&&last==instant_health_delta(potion,true,.5f));
    assert(c.apply_instant(feet,1.8f,player,true,false,open,hp));
    assert(calls==3&&!c.apply_instant(feet,1.8f,player,true,false,open,hp));
    for(int age=0;age<50;++age)if(c.advance())
        assert(!c.apply_instant(feet,1.8f,a,false,false,open,hp));
    assert(calls==3&&a.empty()&&b.empty()&&player.empty());
    assert(c.alive());
    Lingering_Potion::Cloud spent{{12.5f,64.1f,8.5f},potion};
    while(!spent.advance()){}
    auto blocked=[](int){return false;}; // owner declines HP; cloud already reserved the dose.
    assert(spent.apply_instant(feet,1.8f,a,false,false,open,blocked));
    assert(!spent.apply_instant(feet,1.8f,a,false,false,open,hp)&&calls==3);
    Lingering_Potion::Cloud old{{12.5f,64.1f,8.5f},*potion_of(B::Lingering_First)};
    std::ostringstream yes,no;Lingering_Potion::save(yes,{c,old});Lingering_Potion::save(no,{old});
    assert(yes.str()==no.str());
    std::istringstream in(yes.str());std::vector<Lingering_Potion::Cloud> reopened;
    assert(Lingering_Potion::load(in,reopened)&&reopened.size()==1&&reopened[0].effect.effect==E::Regeneration);
    for(unsigned effect_id:{12,13}){
        std::istringstream invalid("OC_POTION_CLOUDS 1 1\n12.5 64.1 8.5 10 2000 "+std::to_string(effect_id)+" 0 0 0\n");
        assert(!Lingering_Potion::load(invalid,reopened)&&reopened.size()==1&&reopened[0].effect.effect==E::Regeneration);
    }
    while(c.alive())c.advance();
    assert(!c.apply_instant(feet,1.8f,a,false,false,open,hp));
}
#endif
int main(int argc,char** argv){
    if(argc>1&&std::string_view(argv[1])=="baseline"){cmp();return 0;}
    for(unsigned i=0;i<4;i++){
        const B linger=B(1268+i),tip=B(1272+i);
        assert(is_potion(linger)&&is_lingering(linger)&&!is_drinkable(linger));
        assert(!is_potion(tip)&&Arrow_Ammo::tipped(tip));
        assert(lingering_variant(splashes[i])==linger);
        assert(Infusion::batch_result(splashes[i],B::Rift_Mist_Flask)==linger);
        assert(Infusion::batch_result(drinks[i],B::Rift_Mist_Flask)==B::Air);
        assert(Infusion::batch_result(linger,B::Glow_Shard)==B::Air);
        assert(Arrow_Ammo::tipped_from(linger)==tip&&Arrow_Ammo::tipped_from(splashes[i])==B::Air);
        check(potion_of(linger),i);check(Arrow_Ammo::effect(tip),i);
        const auto info=potion_of(linger).value();
        const int heal=4<<int(i%2),harm=6<<int(i%2);
        assert(instant_health_delta(info,false)==(i<2?heal:-harm));
        assert(instant_health_delta(info,true)==(i<2?-harm:heal));
        Status_Effects effect;effect.apply(info.effect,100.f,info.amplifier);assert(effect.empty());
#ifdef OC_STAGE127_INSTANT_CLOUD
        cloud(i);
#endif
    }
    std::cout<<"PASS instant form IDs, batch, conversions, undead inversion, no timed-slot leakage\n";
}
