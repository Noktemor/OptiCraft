#include "world/crafting/Infusion.h"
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
    m_properties.resize(1024);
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
    assert(Infusion::batch_result(drink_variant(B::Potion_Speed_II),B::Glow_Shard)==B::Air);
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
