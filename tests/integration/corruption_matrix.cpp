// Independent OC recipe/behavior matrix. 'baseline' serializes little-endian
// historical recipe/potion outputs, omitting only the deliberate new pairs.
// Standalone compile with -DOC_CORRUPTION_STUB_BLOCKS and production Status_Effects.cpp.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/crafting/Infusion.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "mobs/Effect_Perception.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>
#include <bit>
#include <string_view>
using B=Block_Types;
using E=Status_Effect;
namespace S=Block_Entity_Slots;
constexpr auto eye=B::Fermented_Spider_Eye;
constexpr std::array starter{B::Potion_Night,B::Potion_Speed,B::Potion_Jump};
constexpr std::array target{B::Potion_Veil,B::Potion_Slowness,B::Potion_Slowness};
constexpr std::array effect{E::Invisibility,E::Slowness,E::Slowness};
#ifdef OC_CORRUPTION_STUB_BLOCKS
Block_Registry::Block_Registry(){m_properties.resize(1300);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}
#endif
static B form(B splash,bool long_potion,unsigned f){
    if(long_potion)splash=extended_variant(splash);
    assert(splash!=B::Air);
    if(f==0)return drink_variant(splash);
    if(f==2)return lingering_variant(splash);
    return splash;
}
static bool new_input(B b, bool legacy){
    for(auto s:starter)for(bool l:{false,true}){
        if(legacy){if(b==form(s,l,1))return true;}
        else for(unsigned f=0;f<3;++f)if(b==form(s,l,f))return true;
    }
    return false;
}
static void cmp(){
    auto word=[](unsigned v){std::cout.put(char(v&255));std::cout.put(char((v>>8)&255));};
    for(unsigned i=0;i<=1275;++i){
        const auto t=B(i);auto p=potion_of(t);
        word(bool(p));if(p){word(unsigned(p->effect));word(p->amplifier);
            auto bits=std::bit_cast<uint32_t>(p->duration);word(bits);word(bits>>16);}
        word(is_drinkable(t));word(is_extended_potion(t));word(is_lingering(t));
        word(unsigned(drink_variant(t)));word(unsigned(splash_variant(t)));word(unsigned(extended_variant(t)));
        word(unsigned(lingering_variant(t)));word(Arrow_Ammo::tipped(t));word(unsigned(Arrow_Ammo::tipped_from(t)));
        for(unsigned j=0;j<=1275;++j){
            auto reagent=B(j);
            if(reagent!=eye||!new_input(t,true))word(unsigned(Infusion::result(t,reagent)));
            if(reagent!=eye||!new_input(t,false))word(unsigned(Infusion::batch_result(t,reagent)));
        }
    }
}
static void batch(unsigned f,bool l){
    Block_Entity e{};e.type=Block_Entity_Type::Infusion_Station;e.slots.resize(S::infusion);
    for(unsigned i=0;i<3;++i)e.slots[Infusion::vessels[i]]={form(starter[i],l,f),1};
    e.slots[S::infusion_reagent]={eye,2};
    e.slots[S::infusion_fuel]={B::Cinder_Salt,1};
    assert(Infusion::plan(e).count==3);
    assert(!Infusion::tick(e,.05f)&&e.brew_charges==19&&e.slots[S::infusion_reagent].count==2);
    assert(!Infusion::tick(e,10.f)&&Infusion::tick(e,10.f)&&e.brew_charges==19);
    assert(e.slots[S::infusion_reagent].count==1&&e.slots[S::infusion_fuel].is_empty());
    for(unsigned i=0;i<3;++i){
        const auto vessel=e.slots[Infusion::vessels[i]];
        assert(vessel.type==form(target[i],l,f)&&vessel.count==1);
        const auto p=potion_of(vessel.type);
        const float base=i==0?30.f:5.f;
        assert(p&&p->effect==effect[i]&&p->amplifier==0&&p->duration==base*(l?2.f:1.f)*(f==2?.25f:1.f));
        Status_Effects active;active.apply(p->effect,p->duration,p->amplifier);
        Status_Effects reopened;assert(reopened.deserialize(active.serialize())&&reopened.serialize()==active.serialize());
        if(i==0){
            const auto base_range=Effect_Perception::range(30.f,1.f);
            const auto hidden=Effect_Perception::range(30.f,reopened.visibility_factor());
            assert(std::abs(hidden-9.f)<.001f&&12.f>hidden&&12.f<base_range&&8.f<hidden);
        }else assert(std::abs(reopened.speed_factor()-.8f)<.0001f);
        reopened.update(p->duration);assert(reopened.empty()&&reopened.speed_factor()==1.f&&reopened.visibility_factor()==1.f);
    }
    assert(!Infusion::tick(e,20.f)&&e.slots[S::infusion_reagent].count==1&&e.brew_charges==19);
}

static void invalid_and_mixed(){
    Block_Entity e{};e.type=Block_Entity_Type::Infusion_Station;e.slots.resize(S::infusion);e.brew_charges=5;
    e.slots[S::infusion_reagent]={eye,2};
    const auto a=Infusion::vessels[0],b=Infusion::vessels[1],c=Infusion::vessels[2];
    e.slots[a]={B::Potion_Speed_II,1};
    e.slots[b]={B::Potion_Jump,2}; // malformed stack; do not split or overwrite
    e.slots[c]={B::Potion_Night,1}; e.slots[c].custom_name="admitted-not";
    assert(Infusion::plan(e).count==0&&!Infusion::tick(e,20.f));
    assert(e.brew_charges==5&&e.slots[S::infusion_reagent].count==2);
    assert(e.slots[a].type==B::Potion_Speed_II&&e.slots[b].count==2&&e.slots[c].custom_name=="admitted-not");
    e.slots[b]={B::Potion_Jump,1};
    assert(Infusion::plan(e).count==1&&!Infusion::tick(e,.05f)&&e.brew_charges==4);
    assert(Infusion::tick(e,20.f)&&e.slots[S::infusion_reagent].count==1);
    assert(e.slots[b].type==B::Potion_Slowness&&e.slots[b].count==1);
    assert(e.slots[a].type==B::Potion_Speed_II&&e.slots[c].custom_name=="admitted-not");
    assert(!Infusion::tick(e,20.f)&&e.brew_charges==4&&e.slots[S::infusion_reagent].count==1);
}
int main(int argc,char** argv){
    if(argc>1&&std::string_view(argv[1])=="baseline"){cmp();return 0;}
    for(bool l:{false,true})for(unsigned f=0;f<3;++f)batch(f,l);
    invalid_and_mixed();
    for(B s:{B::Potion_Night_II,B::Potion_Speed_II,B::Potion_Jump_II,B::Potion_Veil,B::Potion_Slowness})
        for(unsigned f=0;f<3;++f)assert(Infusion::batch_result(form(s,false,f),eye)==B::Air);
    for(bool l:{false,true})for(unsigned i=0;i<3;++i)
        assert(Infusion::result(form(starter[i],l,1),eye)==form(target[i],l,1));
    assert(Infusion::batch_result(B::Water_Flask,eye)==B::Weakness_Draught);
    assert(Infusion::result(B::Alchemy_Base,eye)==B::Weakness_Splash);
    assert(Infusion::batch_result(B::Healing_Draught,eye)==B::Harming_Draught);
    assert(Infusion::batch_result(B::Healing_Draught_II,eye)==B::Harming_Draught_II);
    assert(Infusion::batch_result(B::Healing_Lingering,eye)==B::Air);
    std::cout<<"PASS corruption tier/form/cost, unchanged strong/instant/base, timed codec and exact production speed/perception factors\n";
}
