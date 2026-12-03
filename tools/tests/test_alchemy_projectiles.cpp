#include "world/crafting/Infusion.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Container_Session.h"
#include "entities/effects/Status_Effects.h"
#include "entities/hostile/Hostile_Extras.h"
#include "mobs/Mob_Hit_Zone.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <cassert>
#include "world/storage/World_File.h"
#include <cmath>
#include <iostream>
#include <limits>
#include "mobs/Owned_Animal_Save.h"
#include "mobs/Carrier_Save.h"
#include <sstream>
using B=Block_Types;
int main(){
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    auto& registry=Block_Registry::get_instance();
    for(int i=637;i<=677;++i)assert(registry.is_known(i));
    assert(max_stack_for(B::Bow)==1&&get_block_props(B::Bow).max_durability==384);
    assert(block_entity_type_for(B::Alchemy_Station)==Block_Entity_Type::Infusion_Station);
    assert(block_entity_type_from_name("infusion_station")==Block_Entity_Type::Infusion_Station);
    auto check_recipe=[&](std::initializer_list<const char*> names,B output,int count){std::array<Item_Stack,9> grid{};int i=0;for(auto name:names){auto id=registry.get_block_id(name);assert(id);grid[i++]={static_cast<B>(id),1};}const auto* r=Recipe_Registry::get_instance().match(grid);if(!r||r->output_type!=output||r->output_count!=count)std::cerr<<"Recipe conflict for "<<get_block_props(output).name<<": "<<(r?r->name:"none")<<"\n";assert(r&&r->output_type==output&&r->output_count==count);};
    check_recipe({"Iron Ingot","Iron Ingot","Cobblestone","Glass"},B::Alchemy_Station,1);
    check_recipe({"Glass","Glass","Glass"},B::Alchemy_Base,3);
    check_recipe({"Stick","Stick","Stick","White Wool"},B::Bow,1);
    check_recipe({"Stick","Feather","Cobblestone"},B::Arrow,4);
    check_recipe({"Snow Layer","Snow Layer"},B::Snowball,1);
    const B reagents[]={B::Apple,B::Sugar,B::Feather,B::Slimeball,B::Mushroom,B::Iron_Ingot,B::Raw_Fish,B::Coal,B::Rare_Mineral,B::Glow_Berry};
    unsigned cycles=0;
    for(B reagent:reagents){auto base=Infusion::result(B::Alchemy_Base,reagent);auto strong=Infusion::result(base,B::Rift_Crystal);assert(potion_of(base)->amplifier==0&&potion_of(strong)->amplifier==1);assert(potion_of(base)->effect==potion_of(strong)->effect);
        for(auto pair:{std::pair{B::Alchemy_Base,reagent},std::pair{base,B::Rift_Crystal},std::pair{base,Infusion::glass},std::pair{strong,Infusion::glass}}){
            for(int n=1;n<=64;++n){auto e=Block_Entity::make(Block_Entity_Type::Infusion_Station);e.slots[0]={pair.first,n};e.slots[1]={pair.second,n};
                for(int i=0;i<79;++i)assert(!Infusion::tick(e,.05f));assert(Infusion::tick(e,.05f));assert(e.slots[2].type==Infusion::result(pair.first,pair.second)&&e.slots[2].count==1);assert(e.slots[0].count==n-1&&e.slots[1].count==n-1);++cycles;
                e.slots[0]={pair.first,n};e.slots[1]={pair.second,n};e.slots[2].count=64;for(int i=0;i<100;++i)assert(!Infusion::tick(e,.05f));assert(e.slots[0].count==n&&e.slots[1].count==n&&e.cook_progress==0);++cycles;
            }
        }
    }
    for(unsigned id=654;id<=677;++id){if(id>=670&&id<=673)continue;auto d=static_cast<B>(id);assert(is_drinkable(d)&&is_potion(d));auto ball=splash_variant(d);assert(!is_drinkable(ball)&&drink_variant(ball)==d);assert(Infusion::result(ball,Infusion::glass)==d&&potion_of(d)->effect==potion_of(ball)->effect&&potion_of(d)->amplifier==potion_of(ball)->amplifier);}
    unsigned snapshots=0;
    for(int tier=0;tier<2;++tier)for(int step=0;step<100;++step){Status_Effects a;for(unsigned kind=0;kind<status_effect_count;++kind)a.apply(static_cast<Status_Effect>(kind),20.f+kind,tier);for(int i=0;i<step;++i){a.update(.05f);a.take_poison_ticks();}Status_Effects b;assert(b.deserialize(a.serialize()));assert(b.serialize()==a.serialize());auto old=b.serialize();assert(!b.deserialize("1 0 0 0 1 99 20 0")&&b.serialize()==old);for(int i=0;i<600;++i){assert(a.update(.05f)==b.update(.05f));assert(a.take_poison_ticks()==b.take_poison_ticks());assert(a.serialize()==b.serialize());}++snapshots;}
    {auto path=std::filesystem::temp_directory_path()/"opticraft_effect_world_test.json";World_File world(path);World_Settings a,b;Status_Effects effects;effects.apply(Status_Effect::Fire_Resistance,22.f,1);a.player_effects=effects.serialize();assert(world.save(a)&&world.load(b)&&b.player_effects==a.player_effects);std::filesystem::remove(path);}
    std::cout<<snapshots<<" status snapshots, world file round trip and 20 draught mappings passed\n";
    {Status_Effects state;state.apply(Status_Effect::Invisibility,30,0);assert(std::abs(state.visibility_factor()-.3f)<1e-5);state.apply(Status_Effect::Invisibility,60,1);assert(std::abs(state.visibility_factor()-.15f)<1e-5);state.apply(Status_Effect::Night_Vision,60,0);assert(state.night_vision_floor()==.48f);state.apply(Status_Effect::Night_Vision,120,1);assert(state.night_vision_floor()==.72f);state.update(.75f);auto snapshot=state.serialize();std::stringstream file;file<<Pet_Save::magic<<'\n';
    for(unsigned i=0;i<8192;++i){Pet_Save::Record pet;pet.kind=i%2?Aquatic::Kind::Cat:Aquatic::Kind::Dog;pet.position={float(i),80,0};pet.health=4;pet.effects=snapshot;Pet_Save::write(file,pet);}
    for(unsigned i=0;i<2048;++i){Horse_Save::Record horse;horse.position={float(i),80,0};horse.hp=12;horse.effects=snapshot;Horse_Save::write(file,horse);}
    // Old records, without snapshot, must still parse.
    file<<unsigned(Aquatic::Kind::Cat)<<" 0 80 0 4 0 0 0 0\nH 0 80 0 12 0 0 0 0 0 0 0\n";
    unsigned pets=0,horses=0;auto validate=[&](const std::string& data,unsigned n,unsigned expected){if(n==expected){assert(data.empty());return;}Status_Effects restored;assert(restored.deserialize(data));assert(restored.serialize()==snapshot);};
    assert(Owned_Animal_Save::read_all(file,[&](const Pet_Save::Record& r){validate(r.effects,pets++,8192);},[&](const Horse_Save::Record& r){validate(r.effects,horses++,2048);}));assert(pets==8193&&horses==2049);
    for(unsigned n:{0u,27u,54u,81u}){Block_Entity cargo;cargo.slots.resize(n);if(n)cargo.slots.back()={B::Iron_Helmet,1,9,2};std::stringstream carrier;Carrier_Save::write(carrier,{0,80,0},35,&cargo,snapshot);Carrier_Save::Record record;assert(Carrier_Save::read(carrier,record,1024));assert(record.cargo.slots.size()==n&&record.effects==snapshot);if(n)assert(record.cargo.slots.back().damage==9);}
    std::stringstream legacy("0 80 0 35 0\n");Carrier_Save::Record record;assert(Carrier_Save::read(legacy,record,1024)&&record.effects.empty());state.update(121);assert(state.visibility_factor()==1&&state.night_vision_floor()==0);std::cout<<"10242 pet/horse records and 5 carrier records, effect expiry and legacy formats passed\n";}
    auto e=Block_Entity::make(Block_Entity_Type::Infusion_Station);e.slots[0]={B::Alchemy_Base,2};e.slots[1]={B::Sugar,2};
    for(int i=0;i<40;++i)assert(!Infusion::tick(e,.05f));e.slots[1]={B::Apple,2};assert(!Infusion::tick(e,.05f));assert(e.cook_progress<.06f);
    e.slots[2]={B::Potion_Regeneration,3};Block_Entity_Map map;map[{1,2,3}]=e;
    auto path=std::filesystem::temp_directory_path()/"opticraft_alchemy_test.json";assert(Block_Entity_Store::save(path,map));Block_Entity_Map restored;assert(Block_Entity_Store::load(path,restored));std::filesystem::remove(path);auto& re=restored.at({1,2,3});assert(re.type==e.type&&re.slots[2].count==3&&re.slots[0].count==2&&re.slots[1].type==B::Apple);
    assert(std::abs(re.cook_progress-e.cook_progress)<.0001f&&re.infusion_input==B::Alchemy_Base&&re.infusion_reagent==B::Apple);
    Inventory inventory;Container_Session session;session.open(re);inventory.try_add(B::Sugar,4); // quick move into reagent must never fill output
    for(size_t i=0;i<Inventory::k_panel_slot_count;++i)if(inventory.get_panel_slot(i).type==B::Sugar)session.quick_move(3+i,inventory);
    assert(re.slots[2].count==3&&re.slots[2].type==B::Potion_Regeneration);
    unsigned effects=0;
    for(int hz:{20,60,120})for(int tier:{0,1})for(int seconds=1;seconds<=40;++seconds){Status_Effects s;s.apply(Status_Effect::Regeneration,float(seconds),tier);s.apply(Status_Effect::Poison,float(seconds),tier);int regen=0,poison=0;for(int i=0;i<hz*(seconds+2);++i){regen+=s.update(1.f/hz);poison+=s.take_poison_ticks();}assert(s.empty());assert(std::abs(regen-int(seconds*(tier+1)/2.5f))<=1);assert(std::abs(poison-int(seconds*(tier+1)/2.f))<=1);++effects;}
    Status_Effects s;s.apply(Status_Effect::Speed,2,1);s.apply(Status_Effect::Speed,100,0);assert(s.slots()[0].remaining==2);s.apply(Status_Effect::Slowness,2,0);assert(std::abs(s.speed_factor()-1.2f)<.001f);s.apply(Status_Effect::Resistance,1,1);assert(std::abs(s.damage_factor()-.6f)<.001f);s.apply(Status_Effect::Jump_Boost,1,1);assert(s.jump_factor()>1.6f);s.clear();assert(s.empty()&&s.damage_factor()==1.f);s.apply(Status_Effect::Poison,std::numeric_limits<float>::infinity(),1);assert(s.empty());s.apply(Status_Effect::Poison,.01f,0);s.update(5);assert(s.take_poison_ticks()==0);
    unsigned rays=0;for(int i=-50;i<=50;++i)for(int j=-50;j<=50;++j){glm::vec3 a(i*.1f,0,j*.1f);auto dir=glm::vec3(0,1,0);float d=mob_ray_aabb(a,dir,{-1,1,-1},{1,2,1},3);assert((d>=0)==(i>=-10&&i<=10&&j>=-10&&j<=10));++rays;}
    std::cout<<cycles<<" infusion/blocked output scenarios, "<<effects<<" effect time scenarios, "<<rays<<" segment/AABB cases, actual crafting registry and station save/load passed\n";
}
