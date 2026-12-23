#include "world/crafting/Infusion.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "entities/effects/Potion_Drink.h"
#include <cassert>
#include <iostream>
using B=Block_Types;
using E=Status_Effect;
namespace S=Block_Entity_Slots;

Block_Registry::Block_Registry(){m_properties.resize(1250);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}

int main(){
    assert(unsigned(B::Weakness_Draught)==1239&&unsigned(B::Weakness_Splash)==1240);
    assert(is_potion(B::Weakness_Draught)&&is_potion(B::Weakness_Splash));
    assert(is_drinkable(B::Weakness_Draught)&&!is_drinkable(B::Weakness_Splash));
    assert(splash_variant(B::Weakness_Draught)==B::Weakness_Splash);
    assert(drink_variant(B::Weakness_Splash)==B::Weakness_Draught);
    auto info=potion_of(B::Weakness_Splash);
    assert(info&&info->effect==E::Weakness&&info->duration==90.f&&!info->instant());
    assert(lingering_variant(B::Weakness_Splash)==B::Weakness_Lingering);
    assert(extended_variant(B::Weakness_Draught)==B::Weakness_Draught_Extended);
    auto station=Block_Entity::make(Block_Entity_Type::Infusion_Station);
    for(auto slot:S::infusion_vessels)station.slots[slot]={B::Water_Flask,1};
    auto& reagent=station.slots[S::infusion_reagent];reagent={B::Fermented_Spider_Eye,1};
    station.slots[S::infusion_fuel]={B::Cinder_Salt,1};
    assert(Infusion::plan(station).count==3&&!Infusion::tick(station,.05f)&&station.brew_charges==19);
    assert(!Infusion::tick(station,10.f)&&Infusion::tick(station,10.f)&&reagent.is_empty());
    for(auto slot:S::infusion_vessels)assert(station.slots[slot].type==B::Weakness_Draught&&station.slots[slot].count==1);
    reagent={B::Gunpowder,2};
    assert(!Infusion::tick(station,.05f)&&Infusion::tick(station,20.f)&&reagent.count==1&&station.brew_charges==18);
    for(auto slot:S::infusion_vessels)assert(station.slots[slot].type==B::Weakness_Splash);
    assert(Infusion::result(B::Alchemy_Base,B::Fermented_Spider_Eye)==B::Weakness_Splash);
    assert(Infusion::result(B::Healing_Splash,B::Fermented_Spider_Eye)==B::Harming_Splash);
    assert(!Infusion::plan(station).count);

    Status_Effects timed;
    timed.apply(E::Instant_Health,10.f,1);timed.apply(E::Instant_Damage,10.f,1);
    assert(timed.empty());
    assert(timed.deserialize("1 0 0 0 2 12 20 0 5 15 0")&&!timed.has(E::Instant_Health)&&timed.has(E::Resistance));
    assert(!timed.deserialize("1 0 0 0 1 13 20 0")&&timed.has(E::Resistance));
    assert(!timed.deserialize("1 0 0 0 2 12 15 0 12 15 0"));
    timed.apply(E::Weakness,90.f,0);
    assert(timed.has(E::Weakness)&&timed.attack_damage(7.f)==3.f&&timed.attack_damage(1.f)==0.f&&timed.damage_factor()==.8f);
    Status_Effects restored;
    assert(restored.deserialize(timed.serialize())&&restored.has(E::Weakness)&&restored.attack_damage(7.f)==3.f);
    restored.update(90.f);
    assert(!restored.has(E::Weakness)&&restored.attack_damage(7.f)==7.f);
    assert(!restored.deserialize("1 0 0 0 2 14 1 0 14 2 0"));
    std::cout<<"PASS: weakness batch (three flasks), splash conversion, timed validation, old slots and outgoing-only damage\n";
}
