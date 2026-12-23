#include "entities/effects/Might_Brews.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "entities/player/Inventory.h"
#include "world/crafting/Infusion.h"
#include <cassert>
#include <iostream>
using B=Block_Types;
using E=Status_Effect;
namespace S=Block_Entity_Slots;

Block_Registry::Block_Registry(){m_properties.resize(1300);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}

int main(){
    using namespace Might_Brews;
    static_assert(unsigned(E::Strength)==10&&unsigned(E::Weakness)==14);
    for(int i=0;i<3;++i){
        assert(unsigned(drinks[i])==1244u+i&&unsigned(splashes[i])==1247u+i&&unsigned(lingering[i])==1250u+i&&unsigned(arrows[i])==1253u+i);
        assert(vessel(drinks[i])&&vessel(splashes[i])&&vessel(lingering[i])&&!vessel(arrows[i]));
        assert(is_drinkable(drinks[i])&&!is_drinkable(splashes[i])&&!is_drinkable(lingering[i]));
        assert(!is_lingering(splashes[i])&&is_lingering(lingering[i])&&!is_potion(arrows[i]));
        assert(splash_variant(drinks[i])==splashes[i]&&drink_variant(splashes[i])==drinks[i]);
        assert(Infusion::batch_result(drinks[i],B::Gunpowder)==splashes[i]);
        assert(Infusion::batch_result(splashes[i],B::Rift_Mist_Flask)==lingering[i]);
        assert(Infusion::batch_result(drinks[i],B::Rift_Mist_Flask)==B::Air);
        assert(Arrow_Ammo::tipped(arrows[i])&&Arrow_Ammo::tipped_from(lingering[i])==arrows[i]);
        assert(!Arrow_Ammo::tipped(splashes[i])&&Arrow_Ammo::tipped_from(drinks[i])==B::Air);
        const auto check=[&](const auto& opt,float mult){
            assert(opt&&opt->effect==E::Strength&&opt->duration==durations[i]*mult&&opt->amplifier==amplifiers[i]&&!opt->instant());
        };
        check(potion_of(drinks[i]),1.f);check(potion_of(splashes[i]),1.f);
        check(potion_of(lingering[i]),.25f);check(Arrow_Ammo::effect(arrows[i]),.125f);
    }
    assert(Infusion::result(B::Alchemy_Base,B::Nether_Ember)==B::Might_Splash);
    assert(Infusion::batch_result(B::Alchemy_Base,B::Nether_Ember)==B::Might_Draught);
    assert(Infusion::batch_result(B::Might_Draught,B::Glowstone_Dust)==B::Might_Draught_II);
    assert(Infusion::batch_result(B::Might_Draught,B::Glow_Shard)==B::Might_Draught_Extended);
    for(auto t:{B::Might_Draught_II,B::Might_Draught_Extended,B::Might_Splash_II,B::Might_Splash_Extended}){
        assert(Infusion::batch_result(t,B::Glowstone_Dust)==B::Air&&Infusion::batch_result(t,B::Glow_Shard)==B::Air);
        assert(Infusion::batch_result(t,B::Rift_Crystal)==B::Air);
    }
    assert(Infusion::batch_result(B::Water_Flask,B::Nether_Ember)==B::Alchemy_Base);
    assert(Infusion::batch_result(B::Water_Flask,B::Fermented_Spider_Eye)==B::Weakness_Draught);
    assert(Infusion::batch_result(B::Potion_Speed,B::Nether_Ember)==B::Air);
    const auto legacy_arrow=Arrow_Ammo::tipped_from(B::Lingering_First);
    assert(unsigned(legacy_arrow)==1024&&Arrow_Ammo::effect(legacy_arrow)->effect==E::Regeneration);
    auto station=Block_Entity::make(Block_Entity_Type::Infusion_Station);
    for(auto slot:S::infusion_vessels)station.slots[slot]={B::Alchemy_Base,1};
    auto& reagent=station.slots[S::infusion_reagent];reagent={B::Nether_Ember,1};
    station.slots[S::infusion_fuel]={B::Cinder_Salt,1};
    assert(Infusion::plan(station).count==3&&!Infusion::tick(station,.05f)&&station.brew_charges==19);
    assert(!Infusion::tick(station,10.f)&&Infusion::tick(station,10.f)&&reagent.is_empty());
    for(auto slot:S::infusion_vessels)assert(station.slots[slot].type==B::Might_Draught&&station.slots[slot].count==1);
    Status_Effects effects;assert(effects.deserialize("1 0 0 0 1 10 13 1"));
    assert(effects.has(E::Strength)&&effects.amplifier(E::Strength)==1);
    effects.update(13.f);
    assert(!effects.has(E::Strength));
    std::cout<<"PASS: twelve Might IDs, three durations, conversions, real three-vessel batch and old potion/effect IDs\n";
}
