#include "entities/hostile/Natural_Hostile_Despawn.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <chrono>
#include <thread>
#include <stdexcept>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using K=Hostile_Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static W::Record row(K kind,V p,bool natural,std::string name={},bool owner=false){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kind);r.position=p;r.tier=2;r.hp=hostile_stats(kind,2).max_health;r.natural_ambient=natural;r.custom_name=std::move(name);
    if(owner){Mob_Equipment gear;Item_Stack helmet{B::Iron_Helmet,1,3};helmet.custom_name="Owned gear";ck(gear.equip_armor_from(helmet),"gear");W::capture_equipment(r,gear);}
    ck(W::valid(r),"row");return r;
}
static std::string rows(float y){
    std::ostringstream out;out<<W::v22_magic<<'\n';
    W::write(out,row(K::Spider,{8.5f,y,8.5f},true),22);
    W::write(out,row(K::Skeleton,{24.5f,y,8.5f},true,"Named persistent"),22);
    W::write(out,row(K::Zombie,{8.5f,y,24.5f},true,{},true),22);
    W::write(out,row(K::Witch,{24.5f,y,24.5f},false),22);ck(bool(out),"rows");return out.str();
}
static std::string snapshot(Mobs_Update& m){std::ostringstream out;m.save_wild(out);ck(bool(out),"snapshot");return out.str();}
static void inspect(std::string text,bool despawn){
    std::istringstream in(text);W::Store s;s.load(in);unsigned ambient=0,named=0,equipped=0,scripted=0;
    s.each([&](const W::Record&r){
        if(r.kind==unsigned(K::Spider)){ck(r.natural_ambient,"ambient provenance");++ambient;}
        else if(r.kind==unsigned(K::Skeleton)){ck(r.natural_ambient&&r.custom_name=="Named persistent","named control");++named;}
        else if(r.kind==unsigned(K::Zombie)){Mob_Equipment g;ck(r.natural_ambient&&W::restore_equipment(r,g)&&g.recoverable_armor&&g.get(Mob_Equipment_Slot::Helmet).custom_name=="Owned gear","gear recovery");++equipped;}
        else if(r.kind==unsigned(K::Witch)){ck(!r.natural_ambient,"scripted control");++scripted;}
    });ck(ambient==unsigned(!despawn)&&named==1&&equipped==1&&scripted==1&&s.count()==(despawn?3:4),"exact population");
}
static void rules(){
    namespace D=Natural_Hostile_Despawn;
    ck(!D::outside({128,0,0},{0,0,0})&&D::outside({128.01f,0,0},{0,0,0}),"exact radius");
    ck(D::outside({0,129,0},{0,0,0})&&!D::outside({64,64,64},{0,0,0}),"true 3D distance");
    unsigned cases=0;
    for(unsigned k=0;k<unsigned(K::Count);++k){
        if(!W::valid_hostile_kind(k))continue;
        auto r=row(K(k),{8,7,8},false);
        r.natural_ambient=true;
        ck(W::valid(r)==D::ordinary(K(k)),"species eligibility");
        if(D::ordinary(K(k))){
            std::ostringstream fast,legacy,old;ck(W::write_fast_row(fast,r,22),"fast");W::write_legacy_row(legacy,r,22);ck(fast.str()==legacy.str(),"byte exact");
            std::istringstream in(fast.str());W::Record restored;ck(W::read(in,restored,22)&&restored.natural_ambient,"roundtrip");
            W::write(old,r,21);ck(!old,"old format refuses lost provenance");
        }++cases;
    }
    auto r=row(K::Zombie,{8,7,8},false);std::ostringstream text;W::write(text,r,21);std::istringstream old(text.str());W::Record restored;ck(W::read(old,restored,21)&&!restored.natural_ambient,"old rows stay protected");
    auto natural=row(K::Zombie,{8,7,8},true);W::Store s;s.add(natural);s.add(r);ck(s.has_natural_ambient(),"counter");
    std::ostringstream a,b;s.save_sleeping(a,22,[](auto&){return true;});s.save_sleeping(b,22,[](auto&){return true;});ck(a.str()==b.str(),"cache exact");
    s.wake({8,7,8},32,8,[](auto& x){return x.natural_ambient;});ck(!s.has_natural_ambient()&&s.count()==1,"wake decrements");
    s.add(natural);s.remove_if([](auto& x){return x.natural_ambient;});ck(!s.has_natural_ambient()&&s.count()==1,"remove decrements");
    std::cout<<"PASS "<<cases<<" species masks, codec/cache/count, exact radius and legacy protection\n";
}
static void native(Chunk_Manager& w){
    rules();for(bool survival:{false,true}){
        Mobs_Update m;m.set_hostiles_enabled(true);std::istringstream in(rows(7));m.load_wild(in);Mob_Player_View v;v.position={16.5f,7,16.5f};v.alive=true;v.survival=false;v.natural_spawning=false;v.night=true;v.sky_brightness=0;v.spawn_radius=96;
        Dropped_Item_Manager drops;for(int i=0;i<20;++i)m.update_tick(.05f,v,w,drops);unsigned bodies=0;m.visit_pressure_bodies([&](auto,float){++bodies;});ck(bodies==4,"all active");
        inspect(snapshot(m),false);
        v.position={100,7,16.5f};v.survival=survival;m.update_tick(.05f,v,w,drops);inspect(snapshot(m),false);
        v.position={200,7,16.5f};m.update_tick(.05f,v,w,drops);inspect(snapshot(m),survival);
        ck(drops.get_items().empty(),"despawn no loot, XP or owner object");
    }
    {Mobs_Update m;m.set_hostiles_enabled(true);
        std::ostringstream text;text<<"OC_BOAT_ANIMALS_2\n1 ";W::write(text,row(K::Zombie,{16.5f,7,16.5f},true),22);
        std::istringstream input(text.str());ck(m.load_boat_animals(&input,[](uint64_t,V){return true;}),"natural boat owner");
        std::ostringstream out;m.save_boat_animals(out);ck(out.str().starts_with("OC_BOAT_ANIMALS_2")&&bool(out),"adaptive carrier format");
        std::istringstream saved(out.str());std::string header;std::getline(saved,header);uint64_t id;W::Record actor;ck(bool(saved>>id)&&id==1&&W::read(saved,actor,22)&&actor.natural_ambient,"seated provenance");
        ck(m.release_boat_animal(1,{16.5f,7,16.5f}),"release seat");std::istringstream wild(snapshot(m));W::Store records;records.load(wild);
        ck(records.count()==1&&records.has_natural_ambient(),"release retains provenance");
    }
    std::cout<<"PASS actual owner movement, ordinary ambient despawn, creative and three persistent controls\n";
}
int main(int argc,char**argv)try{
    ck(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");
    if(mode=="verify"){std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"wild");inspect(std::string{std::istreambuf_iterator<char>(in),{}},true);std::ifstream di(root/"dropped_items.txt");Dropped_Item_Manager d;if(di)ck(d.load(di),"drops");ck(d.get_items().empty(),"no generated death loot");std::cout<<"PASS persisted 3 protected owners, natural spider absent, zero loot\n";return 0;}
    ck(fs::create_directories(root),"fresh");World_Settings s;s.name="Natural despawn";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="creative";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=16.5f;s.player_y=mode=="seed"?705:7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);ck(f.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,mode=="seed"?0:6,z,B::Stone);
    auto key=gen->get_storage_key();ck(f.save_chunk(0,mode=="seed"?22:0,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs.txt");out<<rows(705);ck(bool(out),"rows");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16.5f,7,16.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));}ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
