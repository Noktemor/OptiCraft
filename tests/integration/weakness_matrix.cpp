// Native rule regression. Link Status_Effects.cpp and define
// WEAKNESS_STAGE126_STUB_REGISTRY for the standalone CTest target.
// 'baseline' prints ordered little-endian records for Stage125/126 comparison.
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
constexpr B drink=B(1239),splash=B(1240),dlong=B(1262),slong=B(1263),cloud=B(1264),clong=B(1265),arrow=B(1266),along=B(1267);
#ifdef WEAKNESS_STAGE126_STUB_REGISTRY
Block_Registry::Block_Registry(){m_properties.resize(1300);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}
#endif
static void effect(std::optional<Potion_Info> p,float seconds){
    assert(p&&p->effect==E::Weakness&&p->duration==seconds&&p->amplifier==0&&!p->instant());
}
static void cmp(){
    // Exhaustive previously assigned ID pair matrix; the intended new transitions
    // replace only these previously void intersections. Emit canonical LE u16.
    auto word=[](unsigned v){std::cout.put(char(v&255));std::cout.put(char((v>>8)&255));};
    for(unsigned i=0;i<=1261;i++){
        auto p=potion_of(B(i)); word(bool(p));if(p){word(unsigned(p->effect));word(p->amplifier);
            auto b=std::bit_cast<uint32_t>(p->duration);word(b);word(b>>16);}
        word(is_drinkable(B(i)));word(is_extended_potion(B(i)));word(Arrow_Ammo::tipped(B(i)));
        word(unsigned(drink_variant(B(i))));word(unsigned(splash_variant(B(i))));
        if(B(i)!=drink&&B(i)!=splash)word(unsigned(extended_variant(B(i))));
        if(B(i)!=splash)word(unsigned(lingering_variant(B(i))));
        word(unsigned(Arrow_Ammo::tipped_from(B(i))));
        for(unsigned j=0;j<=1261;j++){
            if((B(i)==drink||B(i)==splash)&&B(j)==B::Glow_Shard)continue;
            if(B(i)==splash&&B(j)==B::Rift_Mist_Flask)continue;
            word(unsigned(Infusion::result(B(i),B(j))));
            word(unsigned(Infusion::batch_result(B(i),B(j))));
        }
    }
}
static void batch(B from,B reagent,B to){
    namespace S=Block_Entity_Slots;
    Block_Entity e{}; e.type=Block_Entity_Type::Infusion_Station; e.slots.resize(S::infusion);
    e.slots[S::infusion_fuel]={B::Cinder_Salt,1};
    e.slots[S::infusion_reagent]={reagent,1};
    e.slots[Infusion::vessels[0]]={from,1};
    e.slots[Infusion::vessels[1]]={from,1};
    e.slots[Infusion::vessels[2]]={B::Stone,1};
    assert(Infusion::accepts(Infusion::vessels[0],from));
    assert(Infusion::plan(e).count==2);
    assert(!Infusion::tick(e,.05f)&&e.brew_charges==19);
    assert(e.slots[Infusion::vessels[0]].type==from);
    assert(Infusion::tick(e,20.f)&&e.brew_charges==19);
    assert(e.slots[Infusion::vessels[0]].type==to&&e.slots[Infusion::vessels[0]].count==1);
    assert(e.slots[Infusion::vessels[1]].type==to&&e.slots[Infusion::vessels[1]].count==1);
    assert(e.slots[Infusion::vessels[2]].type==B::Stone);
    if(reagent==B::Rift_Mist_Flask)assert(e.slots[S::infusion_reagent].type==B::Empty_Flask);
    else assert(e.slots[S::infusion_reagent].is_empty());
    assert(!Infusion::tick(e,20.f));
}
static void cloud_model(B t,float duration){
    auto p=potion_of(t);effect(p,duration);
    Lingering_Potion::Cloud c{{0,64,0},*p};
    Status_Effects player,npc,far,high;
    assert(Lingering_Potion::valid(c));
    for(int i=1;i<=10;i++)assert(c.advance()==(i==10));
    assert(!c.apply({4,64,0},1.8f,far)&&!far.has(E::Weakness));
    assert(!c.apply({0,65,0},1.8f,high)&&!high.has(E::Weakness));
    const auto radius=c.radius_milli;
    assert(c.apply({0,64,0},1.8f,player,true)&&player.has(E::Weakness));
    assert(c.radius_milli==radius-500);
    assert(!c.apply({0,64,0},1.8f,player,true));
    assert(c.apply({0,64,0},1.8f,npc)&&npc.has(E::Weakness));
    assert(!c.apply({0,64,0},1.8f,npc));
    std::ostringstream os;Lingering_Potion::save(os,{c});
    std::istringstream is(os.str());std::vector<Lingering_Potion::Cloud> loaded;
    assert(Lingering_Potion::load(is,loaded)&&loaded.size()==1); auto& lc=loaded[0];
    assert(lc.age==10&&lc.radius_milli==radius-1000&&lc.player_next_age==30);
    assert(!lc.apply({0,64,0},1.8f,player,true)); effect(lc.effect,duration);
    std::istringstream legacy("OC_POTION_CLOUDS 1 1\n0 64 0 10 2000 4 22.5 1 30\n");
    std::vector<Lingering_Potion::Cloud> old;
    assert(Lingering_Potion::load(legacy,old)&&old.size()==1&&old[0].effect.effect==E::Poison);
    assert(old[0].apply({0,64,0},1.8f,npc));
    assert(lc.entity_resume_age==30&&!lc.apply({0,64,0},1.8f,npc));
    std::ostringstream os2;Lingering_Potion::save(os2,loaded);assert(os.str()==os2.str());
    for(const char* tail:{"14 22.499 0 30", "14 60 1 30", "14 240 0 30", "14 60 0 31"}){
        std::istringstream invalid("OC_POTION_CLOUDS 1 1\n0 64 0 10 2000 "+std::string(tail)+"\n");
        assert(!Lingering_Potion::load(invalid,loaded)&&loaded.size()==1&&loaded[0].age==10);
    }
    for(unsigned bad:{12,13,15,16,255}){
        std::istringstream invalid("OC_POTION_CLOUDS 1 1\n0 64 0 10 2000 "+std::to_string(bad)+" 22.5 0 30\n");
        assert(!Lingering_Potion::load(invalid,loaded)&&loaded.size()==1&&loaded[0].effect.effect==E::Weakness);
    }
    while(lc.age<29){lc.advance();assert(!lc.apply({0,64,0},1.8f,npc));}
    assert(lc.advance()&&lc.age==30&&lc.apply({0,64,0},1.8f,npc));
    while(lc.alive())lc.advance();
    assert(!lc.apply({0,64,0},1.8f,npc));
}
int main(int argc,char** argv){
    if(argc>1&&std::string_view(argv[1])=="baseline"){cmp();return 0;}
    effect(potion_of(drink),90);effect(potion_of(splash),90);
    effect(potion_of(dlong),240);effect(potion_of(slong),240);
    assert(extended_variant(drink)==dlong&&extended_variant(splash)==slong);
    assert(is_extended_potion(dlong)&&is_extended_potion(slong));
    assert(drink_variant(slong)==dlong&&splash_variant(dlong)==slong);
    assert(is_drinkable(dlong)&&!is_drinkable(slong));
    assert(lingering_variant(splash)==cloud&&lingering_variant(slong)==clong);
    assert(Arrow_Ammo::tipped_from(cloud)==arrow&&Arrow_Ammo::tipped_from(clong)==along);
    assert(!is_potion(arrow)&&!is_potion(along));
    effect(Arrow_Ammo::effect(arrow),11.25f);effect(Arrow_Ammo::effect(along),30.f);
    batch(B::Water_Flask,B::Fermented_Spider_Eye,drink);batch(drink,B::Glow_Shard,dlong);
    batch(drink,B::Gunpowder,splash);batch(dlong,B::Gunpowder,slong);batch(splash,B::Glow_Shard,slong);
    batch(splash,B::Rift_Mist_Flask,cloud);batch(slong,B::Rift_Mist_Flask,clong);
    assert(Infusion::batch_result(drink,B::Glowstone_Dust)==B::Air);
    assert(Infusion::batch_result(dlong,B::Glow_Shard)==B::Air);
    assert(Infusion::batch_result(clong,B::Gunpowder)==B::Air);
    cloud_model(cloud,22.5f);cloud_model(clong,60.f);
    std::cout<<"PASS Weakness IDs/forms/durations, exact 2-lane fuel/reagents, cloud age/expiry/limits/save\n";
}
