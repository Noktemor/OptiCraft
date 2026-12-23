#include "entities/player/Rotten_Flesh.h"
#include "mobs/Classic_Hostile_Loot.h"
#include "mobs/Spider_Eye_Loot.h"
#include "world/crafting/Infusion.h"
#include "entities/effects/Potion_Drink.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "entities/effects/Tipped_Arrow_Rules.h"
#include "world/blocks/Block_Entity_Store.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <limits>

using B=Block_Types;
using E=Block_Entity_Type;
namespace S=Block_Entity_Slots;
Block_Registry::Block_Registry(){
    m_properties.resize(1100);
    for(std::size_t i=1;i<m_properties.size();++i)m_properties[i].name="item"+std::to_string(i);
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
bool Block_Registry::is_reserved(Block_ID) const{return false;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<std::size_t>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
Block_ID Block_Registry::get_block_id(const std::string& n)const{
    for(std::size_t i=1;i<m_properties.size();++i)if(m_properties[i].name==n)return static_cast<Block_ID>(i);
    return 0;
}
int main(){
    auto station=Block_Entity::make(E::Infusion_Station);
    assert(station.slots.size()==S::infusion);
    for(auto id:S::infusion_vessels)station.slots[id]={B::Water_Flask,1};
    station.slots[S::infusion_reagent]={B::Nether_Ember,1};
    assert(!Infusion::tick(station,20)&&station.slots[3].type==B::Water_Flask);
    station.slots[S::infusion_fuel]={B::Cinder_Salt,2};
    assert(!Infusion::tick(station,.05f)&&station.brew_progress==0.f&&station.brew_charges==19);
    assert(!Infusion::tick(station,9.5f)&&station.brew_progress==9.5f&&station.slots[S::infusion_fuel].count==1);
    auto dir=std::filesystem::temp_directory_path()/("opticraft-brew-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto path=dir/"entities.json";Block_Entity_Map source,dest;
    source.emplace(glm::ivec3(1,5,2),station);
    assert(Block_Entity_Store::save(path,source)&&Block_Entity_Store::load(path,dest));
    auto& restored=dest.at({1,5,2});
    assert(restored.brew_progress==9.5f&&restored.brew_charges==19&&restored.slots[S::infusion_fuel].count==1);
    assert(Infusion::tick(restored,10.5f)&&restored.brew_charges==19&&restored.slots[S::infusion_fuel].count==1);
    assert(restored.slots[S::infusion_reagent].is_empty());
    for(auto id:S::infusion_vessels)assert(restored.slots[id].type==B::Alchemy_Base&&restored.slots[id].count==1);
    restored.slots[S::infusion_reagent]={B::Sugar,1};
    assert(!Infusion::tick(restored,.05f)&&restored.brew_charges==18);
    assert(!Infusion::tick(restored,12.f));
    restored.slots[4]={B::Water_Flask,1};
    assert(Infusion::tick(restored,8.f)&&restored.brew_charges==18); // other eligible flasks continue
    assert(restored.slots[3].type==drink_variant(B::Potion_Speed)&&restored.slots[4].type==B::Water_Flask);
    assert(restored.slots[5].type==drink_variant(B::Potion_Speed));
    restored.slots[S::infusion_reagent]={B::Glow_Shard,1};
    assert(!Infusion::tick(restored,.05f));
    assert(Infusion::tick(restored,20.f)&&restored.brew_charges==17);
    const auto drink=restored.slots[3].type;
    assert(is_extended_potion(drink)&&is_drinkable(drink)&&potion_of(drink)->duration==2*potion_of(B::Potion_Speed)->duration);
    assert(Infusion::batch_result(drink,B::Rift_Crystal)==B::Air);
    restored.slots[S::infusion_reagent]={B::Gunpowder,1};
    assert(!Infusion::tick(restored,.05f));
    assert(Infusion::tick(restored,20.f)&&restored.brew_charges==16);
    const auto splash=restored.slots[3].type;
    assert(is_extended_potion(splash)&&!is_drinkable(splash)&&drink_variant(splash)==drink);
    restored.slots[S::infusion_reagent]={B::Glow_Shard,1};
    assert(!Infusion::tick(restored,20.f)&&restored.brew_charges==16&&restored.slots[S::infusion_reagent].count==1);
    assert(Infusion::batch_result(drink_variant(B::Potion_Speed),B::Rift_Crystal)==drink_variant(B::Potion_Speed_II));
    assert(Infusion::batch_result(B::Alchemy_Base,B::Golden_Carrot)==drink_variant(B::Potion_Night));
    assert(Infusion::reagent(B::Nether_Wart));
    const auto dust=B::Glowstone_Dust;
    assert(Infusion::reagent(dust));
    assert(Infusion::batch_result(B::Healing_Draught,dust)==B::Healing_Draught_II);
    assert(Infusion::batch_result(B::Harming_Splash,dust)==B::Harming_Splash_II);
    assert(Infusion::batch_result(drink_variant(B::Potion_Poison),dust)==drink_variant(B::Potion_Poison_II));
    assert(Infusion::batch_result(B::Potion_Jump,dust)==B::Potion_Jump_II);
    assert(Infusion::batch_result(B::Potion_Regeneration,dust)==B::Potion_Regeneration_II);
    assert(Infusion::batch_result(B::Potion_Speed,dust)==B::Potion_Speed_II);
    assert(Infusion::batch_result(B::Potion_Night,dust)==B::Air);
    assert(Infusion::batch_result(B::Alchemy_Base,dust)==B::Air);
    assert(Infusion::batch_result(B::Healing_Draught_II,dust)==B::Air);
    assert(Infusion::batch_result(extended_variant(B::Potion_Poison),dust)==B::Air);

    assert(Infusion::batch_result(B::Water_Flask,B::Nether_Wart)==B::Alchemy_Base);
    assert(Infusion::batch_result(B::Water_Flask,B::Nether_Ember)==B::Alchemy_Base);
    assert(Infusion::batch_result(B::Alchemy_Base,B::Nether_Wart)==B::Air);

    assert(Infusion::batch_result(drink_variant(B::Potion_Speed_II),B::Glow_Shard)==B::Air);
    {
        const auto healing=*potion_of(B::Healing_Draught);
        const auto strong=*potion_of(B::Healing_Splash_II);
        assert(healing.instant()&&strong.instant()&&healing.duration==0.f);
        assert(instant_health_delta(healing)==4&&instant_health_delta(healing,true)==-6);
        assert(instant_health_delta(strong)==8&&instant_health_delta(strong,true)==-12);
        assert(instant_health_delta(healing,false,.5f)==2&&instant_health_delta(strong,true,.5f)==-6);
        assert(instant_health_delta(strong,true,0.f)==0);
        assert(instant_health_delta(strong,false,std::numeric_limits<float>::quiet_NaN())==0);
        assert(healing.effect!=Status_Effect::Regeneration);
        assert(!is_potion(B::Glistering_Melon)&&!is_drinkable(B::Healing_Splash_II));
        assert(drink_variant(B::Healing_Splash)==B::Healing_Draught);
        assert(splash_variant(B::Healing_Draught_II)==B::Healing_Splash_II);
        assert(lingering_variant(B::Healing_Splash_II)==B::Healing_Lingering_II);
        assert(Infusion::batch_result(B::Healing_Draught_II,B::Glow_Shard)==B::Air);
        assert(Infusion::reagent(B::Glistering_Melon));
        assert(Infusion::batch_result(B::Healing_Splash,B::Glow_Shard)==B::Healing_Splash_II);

        auto batch=Block_Entity::make(E::Infusion_Station);
        batch.slots[S::infusion_fuel]={B::Cinder_Salt,1};
        for(auto slot:S::infusion_vessels)batch.slots[slot]={B::Alchemy_Base,1};
        const auto step=[&](B reagent,B result){
            batch.slots[S::infusion_reagent]={reagent,1};
            assert(!Infusion::tick(batch,.05f)&&Infusion::tick(batch,20.f));
            assert(batch.slots[S::infusion_reagent].is_empty());
            for(auto slot:S::infusion_vessels)assert(batch.slots[slot].type==result);
        };
        step(B::Glistering_Melon,B::Healing_Draught);
        step(B::Glow_Shard,B::Healing_Draught_II);
        step(B::Gunpowder,B::Healing_Splash_II);
        assert(max_stack_for(B::Healing_Splash)==1&&max_stack_for(B::Healing_Draught)==1);

        struct Patient{
            Status_Effects status;
            int hp=9;
            bool is_alive()const{return hp>0;}
            void heal(int n){hp=std::min(20,hp+n);}
            void take_damage(int n){hp=std::max(0,hp-n);}
            Status_Effects& effects(){return status;}
        } patient;
        patient.effects().apply(Status_Effect::Poison,5.f,0);
        const auto original=patient.effects().serialize();
        const auto success=[] {return true;};
        assert(!Potion_Drink::consume(patient,B::Healing_Draught,[]{return false;}));
        assert(!Potion_Drink::consume(patient,B::Healing_Splash,success));
        assert(patient.hp==9&&patient.effects().serialize()==original);
        assert(Potion_Drink::consume(patient,B::Healing_Draught,success)&&patient.hp==13);
        assert(Potion_Drink::consume(patient,B::Healing_Draught_II,success)&&patient.hp==20);
        assert(patient.effects().serialize()==original);
        const auto harm=*potion_of(B::Harming_Draught);
        const auto strong_harm=*potion_of(B::Harming_Splash_II);
        assert(harm.instant()&&strong_harm.instant()&&harm.duration==0.f);
        assert(instant_health_delta(harm)==-6&&instant_health_delta(harm,true)==4);
        assert(instant_health_delta(strong_harm)==-12&&instant_health_delta(strong_harm,true)==8);
        assert(instant_health_delta(strong_harm,false,.5f)==-6&&instant_health_delta(strong_harm,true,.5f)==4);
        assert(instant_health_delta(strong_harm,false,0.f)==0);
        assert(!Potion_Drink::consume(patient,B::Harming_Draught_II,[]{return false;})&&patient.hp==20);
        assert(Potion_Drink::consume(patient,B::Harming_Draught,success,false)&&patient.hp==20);
        assert(Potion_Drink::consume(patient,B::Harming_Draught_II,success)&&patient.hp==8);
        assert(Potion_Drink::consume(patient,B::Harming_Draught_II,success)&&patient.hp==0);
        assert(patient.effects().serialize()==original);
        patient.effects().apply(Status_Effect::Instant_Damage,5.f,0);
        assert(patient.effects().serialize()==original);
        assert(!Potion_Drink::consume(patient,B::Healing_Draught,success)&&patient.hp==0);

        const auto eye=B::Fermented_Spider_Eye;
        assert(Infusion::reagent(eye)&&Infusion::reagent(B::Spider_Eye));
        assert(Infusion::batch_result(B::Alchemy_Base,B::Spider_Eye)==drink_variant(B::Potion_Poison));
        assert(Infusion::batch_result(B::Water_Flask,eye)==B::Weakness_Draught);
        assert(Infusion::batch_result(B::Water_Flask,B::Spider_Eye)==B::Air);
        assert(Infusion::batch_result(B::Healing_Draught,eye)==B::Harming_Draught);
        assert(Infusion::batch_result(B::Healing_Splash_II,eye)==B::Harming_Splash_II);
        assert(Infusion::batch_result(drink_variant(B::Potion_Poison_II),eye)==B::Harming_Draught_II);
        assert(Infusion::batch_result(extended_variant(B::Potion_Poison),eye)==B::Harming_Splash);
        assert(Infusion::batch_result(B::Harming_Draught_II,B::Glow_Shard)==B::Air);
        assert(lingering_variant(B::Harming_Splash_II)==B::Harming_Lingering_II);
        assert(max_stack_for(B::Harming_Draught)==1&&max_stack_for(B::Harming_Splash_II)==1);

        for(auto slot:S::infusion_vessels)batch.slots[slot]={B::Alchemy_Base,1};
        step(B::Spider_Eye,drink_variant(B::Potion_Poison));
        step(eye,B::Harming_Draught);
        step(B::Glow_Shard,B::Harming_Draught_II);
        step(B::Gunpowder,B::Harming_Splash_II);
        step(Infusion::glass,B::Harming_Draught_II);
        for(int i=-1;i<=1;++i){
            auto min=[&](int lo,int){return lo==-1?i:lo;};
            auto max=[&](int lo,int hi){return lo==-1?i:hi;};
            assert(Spider_Eye_Loot::count(min,0)==std::max(0,i));
            assert(Spider_Eye_Loot::count(max,3)==i+3);
        }
    }
    {
        using namespace Classic_Hostile_Loot;
        int successes=0;
        for(int i=0;i<100;++i)successes+=Rotten_Flesh::causes_hunger(i);
        assert(successes==80);
        int calls=0;
        auto below=[&](int lo,int hi){++calls;return hi==9999?249:lo;};
        assert(zombie_rare(below,0,false)==B::Air&&calls==0);
        assert(zombie_rare(below,0,true)==B::Iron_Ingot&&calls==2);
        auto at=[&](int lo,int hi){return hi==9999?250:lo+1;};
        assert(zombie_rare(at,0,true)==B::Air&&zombie_rare(at,1,true)==B::Carrot);
        auto max_pick=[](int lo,int hi){return hi==9999?549:hi;};
        auto end=[](int lo,int hi){return hi==9999?550:hi;};
        assert(zombie_rare(max_pick,3,true)==B::Potato&&zombie_rare(end,3,true)==B::Air);
        assert(count([](int lo,int){return lo;},3)==0&&count([](int,int hi){return hi;},3)==5);

        Status_Effects hunger;
        assert(hunger.deserialize("1 0 0 0 1 4 10 0")&&hunger.has(Status_Effect::Poison));
        hunger.apply(Status_Effect::Hunger,30.f,0);
        assert(std::abs(hunger.hunger_exhaustion(40.f)-3.f)<.0001f);
        assert(hunger.hunger_exhaustion(std::numeric_limits<float>::quiet_NaN())==0);
        Status_Effects restored_hunger;
        assert(restored_hunger.deserialize(hunger.serialize())&&restored_hunger.has(Status_Effect::Hunger));
        restored_hunger.update(29.f);
        assert(std::abs(restored_hunger.hunger_exhaustion(2.f)-.1f)<.0001f);
        restored_hunger.update(1.f);
        assert(!restored_hunger.has(Status_Effect::Hunger)&&restored_hunger.hunger_exhaustion(1.f)==0.f);
    }
    {
        auto preheated=Block_Entity::make(E::Infusion_Station);
        preheated.slots[S::infusion_fuel]={B::Cinder_Salt,1};
        assert(!Infusion::tick(preheated,.05f)&&preheated.brew_charges==20&&preheated.slots[S::infusion_fuel].is_empty());
        source.at({1,5,2})=preheated;
        assert(Block_Entity_Store::save(path,source)&&Block_Entity_Store::load(path,dest));
        auto& s=dest.at({1,5,2});
        assert(s.brew_charges==20&&s.brew_reagent==B::Air);
        s.slots[3]={B::Water_Flask,1};s.slots[S::infusion_reagent]={B::Nether_Ember,1};
        assert(!Infusion::tick(s,.05f)&&s.brew_charges==19);
        s.slots[3]={};
        assert(!Infusion::tick(s,.05f)&&s.brew_charges==19&&s.brew_reagent==B::Air);
    }
    {
        auto s=Block_Entity::make(E::Infusion_Station);
        s.brew_charges=1;
        s.slots[3]={B::Water_Flask,1};s.slots[S::infusion_reagent]={B::Nether_Ember,1};
        assert(!Infusion::tick(s,.05f)&&s.brew_charges==0);
        for(int n=1;n<=399;++n){
            if(n==200)s.slots[4]={B::Water_Flask,1};
            assert(!Infusion::tick(s,.05f));
        }
        source.at({1,5,2})=s;
        assert(Block_Entity_Store::save(path,source)&&Block_Entity_Store::load(path,dest));
        auto& last=dest.at({1,5,2});
        assert(last.brew_charges==0&&Infusion::tick(last,.05f));
        assert(last.slots[3].type==B::Alchemy_Base&&last.slots[4].type==B::Alchemy_Base);
    }
    {
        // Legacy saves had not paid for an in-progress batch until completion.
        auto s=station;
        s.brew_charges=20;
        source.at({1,5,2})=s;
        assert(Block_Entity_Store::save(path,source));
        std::ifstream file(path);
        std::string json{std::istreambuf_iterator<char>(file),{}};
        file.close();
        const std::string marker=",\"brew_reserved\":1";
        assert(json.find(marker)!=std::string::npos);
        json.erase(json.find(marker),marker.size());
        {std::ofstream legacy(path);legacy<<json;}
        assert(Block_Entity_Store::load(path,dest)&&dest.at({1,5,2}).brew_charges==19);
        assert(Block_Entity_Store::save(path,dest)&&Block_Entity_Store::load(path,source));
        assert(source.at({1,5,2}).brew_charges==19);
    }
    {
        const auto linger=lingering_variant(B::Potion_Speed);
        assert(is_lingering(linger)&&is_potion(linger)&&!is_drinkable(linger));
        assert(!is_drinkable(B::Rift_Mist_Flask)&&!is_potion(B::Rift_Mist_Flask));
        assert(potion_of(linger)->duration==.25f*potion_of(B::Potion_Speed)->duration);
        const auto tipped=Arrow_Ammo::tipped_from(linger);
        assert(Arrow_Ammo::arrow(tipped)&&!is_potion(tipped));
        assert(Arrow_Ammo::effect(tipped)->duration==.125f*potion_of(B::Potion_Speed)->duration);
        assert(!Arrow_Ammo::effect(B::Arrow)&&Arrow_Ammo::tipped_from(B::Potion_Speed)==B::Air);
        for(unsigned i=Arrow_Ammo::first;i<=Arrow_Ammo::last;++i)assert(Arrow_Ammo::effect(B(i)));
        assert(Infusion::batch_result(drink_variant(B::Potion_Speed),B::Rift_Mist_Flask)==B::Air);
        assert(Infusion::batch_result(linger,B::Rift_Mist_Flask)==B::Air);
        for(unsigned i=unsigned(B::Lingering_First);i<=unsigned(B::Lingering_Last);++i)
            assert(potion_of(B(i)).has_value());
        auto mix=Block_Entity::make(E::Infusion_Station);mix.brew_charges=1;
        mix.slots[3]={B::Potion_Speed,1};
        mix.slots[4]={B::Potion_Jump_II,1};
        mix.slots[5]={drink_variant(B::Potion_Speed),1};
        mix.slots[S::infusion_reagent]={B::Rift_Mist_Flask,1};
        assert(!Infusion::tick(mix,.05f)&&mix.brew_charges==0);
        assert(Infusion::tick(mix,20.f)&&mix.slots[3].type==linger&&
               mix.slots[4].type==lingering_variant(B::Potion_Jump_II)&&
               mix.slots[5].type==drink_variant(B::Potion_Speed)&&mix.slots[S::infusion_reagent].type==B::Empty_Flask);
        assert(max_stack_for(linger)==1&&max_stack_for(B::Rift_Mist_Flask)==1);
        Lingering_Potion::Cloud cloud{{0,0,0},*potion_of(linger)};
        Status_Effects a,b;
        for(int t=0;t<9;++t){assert(!cloud.advance()&&!cloud.apply({1,0,0},1,a));}
        assert(cloud.radius_milli==3000);
        assert(cloud.advance()&&cloud.age==10&&cloud.radius_milli==2990);
        assert(!cloud.apply({0,2,0},1,a)&&!cloud.apply({3,0,0},1,a));
        assert(cloud.apply({1,0,0},1,a)&&a.has(Status_Effect::Speed)&&cloud.radius_milli==2490);
        assert(!cloud.apply({1,0,0},1,a)&&cloud.apply({1,0,0},1,b));
        assert(a.cloud_target_key()!=b.cloud_target_key());
        while(cloud.age<29){cloud.advance();assert(!cloud.apply({1,0,0},1,a));}
        assert(cloud.advance()&&cloud.apply({1,0,0},1,a)&&cloud.radius_milli==1290);
        Lingering_Potion::Cloud quiet{{0,0,0},*potion_of(linger)};
        for(unsigned age=1;age<260;++age){quiet.advance();assert(quiet.alive());}
        quiet.advance();assert(!quiet.alive());
        Lingering_Potion::Cloud active{{7.125f,65.5f,-2.75f},*potion_of(linger)};
        for(int i=0;i<10;++i)active.advance();
        Status_Effects player;
        assert(active.apply(active.center,1.f,player,true));
        std::stringstream snap;Lingering_Potion::save(snap,{active,quiet});
        std::vector<Lingering_Potion::Cloud> loaded;
        assert(Lingering_Potion::load(snap,loaded)&&loaded.size()==1);
        auto& saved=loaded.front();
        assert(saved.center==active.center&&saved.radius_milli==active.radius_milli&&saved.age==10&&saved.player_next_age==30);
        assert(!saved.apply(saved.center,1,player,true));
        while(saved.age<29){saved.advance();assert(!saved.apply(saved.center,1,player,true));}
        assert(saved.advance()&&saved.apply(saved.center,1,player,true));
        std::stringstream broken("OC_POTION_CLOUDS 1 1\n0 70 0 999 1000 1 30 0 0\n");
        assert(!Lingering_Potion::load(broken,loaded)&&loaded.size()==1&&loaded.front().age==30);
    }
    auto old=Block_Entity::make(E::Infusion_Station);
    old.slots[0]={B::Alchemy_Base,2};old.slots[1]={B::Sugar,1};
    assert(Infusion::tick(old,4.f)&&old.slots[2].type==B::Potion_Speed&&old.slots[0].count==1);
    std::filesystem::remove_all(dir);
}
