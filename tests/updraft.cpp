#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/effects/Potion_Drink.h"
#include "entities/effects/Updraft.h"
#include "world/crafting/Infusion.h"
#include <cassert>
#include <iostream>

using B=Block_Types;
using E=Status_Effect;
Block_Registry::Block_Registry(){m_properties.resize(1410);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id);}
const Block_Properties& Block_Registry::get_properties(B id)const{return get_properties(static_cast<Block_ID>(id));}

static void physics(){
    unsigned accepted=0;
    for(unsigned i=0;i<64;++i){
        const bool may=Updraft::eligible(i&1,i&2,i&4,i&8,i&16,i&32);
        assert(may==(i==1));accepted+=may;
    }
    assert(accepted==1);
    float pos=0,vy=0;
    for(unsigned i=0;i<80;++i){
        const auto t=Updraft::duration-float(i)*.05f;
        vy=Updraft::velocity(vy,-23.f,.05f,t,true);
        assert(vy>1.19f&&vy<=1.200001f);pos+=vy*.05f;
    }
    assert(std::abs(pos-Updraft::max_nominal_rise)<.0001f);
    // Actual falling begins after normal gravity overcomes remaining momentum.
    vy=Updraft::velocity(vy,-23.f,.05f,0.f,true);
    assert(vy>0.f&&vy<.06f);
    assert(Updraft::velocity(vy,-23.f,.05f,0.f,true)<-1.f);
    assert(Updraft::velocity(8.f,-23.f,.05f,2.f,true)>Updraft::rise_speed);
    assert(Updraft::velocity(0.f,-23.f,.05f,1.f,false)<-1.f);
    const auto last=Updraft::velocity(Updraft::rise_speed,-23.f,.05f,.01f,true);
    assert(last>0.f&&last<.29f);
}
struct Drinker{
    Status_Effects state; int hp=9;
    bool is_alive() const{return hp>0;}
    void heal(int n){hp+=n;}
    void take_damage(int n){hp-=n;}
    Status_Effects& effects(){return state;}
};
static void owner(){
    static_assert(unsigned(E::Updraft)==16&&unsigned(E::Instant_Health)==12&&timed_status_effect_index(E::Updraft)==14);
    Drinker p; int commits=0;
    assert(!Potion_Drink::consume(p,B::Updraft_Draught,[] {return false;}));
    assert(p.state.updraft_remaining()==0.f&&p.hp==9);
    p.state.apply(E::Night_Vision,8,0);
    assert(Potion_Drink::consume(p,B::Updraft_Draught,[&]{++commits;return true;}));
    assert(p.hp==9&&commits==1&&p.state.updraft_remaining()==4.f);
    for(int i=0;i<24;++i)p.state.update(.05f);
    Status_Effects loaded;
    assert(loaded.deserialize(p.state.serialize()));
    assert(std::abs(loaded.updraft_remaining()-2.8f)<.00001f&&loaded.has(E::Night_Vision));
    loaded.clear_updraft();
    assert(loaded.has(E::Night_Vision)&&loaded.updraft_remaining()==0.f);
    for(int i=0;i<56;++i)p.state.update(.05f);
    assert(p.state.updraft_remaining()==0.f&&p.state.has(E::Night_Vision));
    assert(loaded.deserialize("1 0 0 0 2 12 3 0 1 9 0"));
    assert(loaded.updraft_remaining()==0.f&&loaded.has(E::Speed)&&!loaded.has(E::Instant_Health));
    const auto before_invalid=loaded.serialize();
    assert(!loaded.deserialize("1 0 0 0 1 16 5 0"));
    assert(!loaded.deserialize("1 0 0 0 1 16 4 2"));
    assert(!loaded.deserialize("1 0 0 0 2 16 4 0 16 3 0"));
    assert(loaded.serialize()==before_invalid);
    loaded.apply(E::Updraft,9,1);assert(loaded.updraft_remaining()==0);
    loaded.apply(E::Updraft,9,0);assert(loaded.updraft_remaining()==4);
    loaded.clear();assert(loaded.empty());
}
static void brew(){
    using namespace Infusion;
    assert(result(B::Alchemy_Base,B::Rift_Crystal)==B::Air);
    assert(batch_result(B::Alchemy_Base,B::Rift_Crystal)==B::Updraft_Draught);
    assert(result(B::Potion_Speed,B::Rift_Crystal)==B::Potion_Speed_II);
    assert(batch_result(B::Water_Flask,B::Rift_Crystal)==B::Air);
    assert(is_drinkable(B::Updraft_Draught)&&!is_lingering(B::Updraft_Draught)&&!base(B::Updraft_Draught));
    assert(max_stack_for(B::Updraft_Draught)==1);
    for(B reagent:{B::Glowstone_Dust,B::Glow_Shard,B::Gunpowder,B::Fermented_Spider_Eye,
                   B::Rift_Mist_Flask,B::Rift_Crystal,B::Nether_Wart,glass})
        assert(batch_result(B::Updraft_Draught,reagent)==B::Air);
    Block_Entity e;e.type=Block_Entity_Type::Infusion_Station;e.slots.resize(Slots::infusion);
    e.slots[vessels[0]]={B::Alchemy_Base,1};e.slots[vessels[1]]={B::Water_Flask,1};
    e.slots[Slots::infusion_reagent]={B::Rift_Crystal,2};
    assert(plan(e).count==1&&!tick(e,20.f));
    assert(e.slots[Slots::infusion_reagent].count==2);
    e.slots[Slots::infusion_fuel]={B::Cinder_Salt,1};
    assert(!tick(e,1.f)&&e.brew_charges==fuel_batches-1);
    assert(!tick(e,19.95f)&&e.slots[vessels[0]].type==B::Alchemy_Base);
    assert(tick(e,.1f)&&e.slots[vessels[0]].type==B::Updraft_Draught&&e.slots[vessels[0]].count==1);
    assert(e.slots[vessels[1]].type==B::Water_Flask&&e.slots[Slots::infusion_reagent].count==1);
    assert(!tick(e,30.f)&&e.slots[Slots::infusion_reagent].count==1);
}
int main(){physics();owner();brew();std::cout<<"PASS Updraft 80-tick rise, physical gates, transactional fueled brew/drink, active reload and legacy ID12 inert\n";}
