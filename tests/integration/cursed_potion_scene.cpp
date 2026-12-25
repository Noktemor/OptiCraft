#include "mobs/village/Village_System.h"
#include "mobs/navigation/Navigation_System.h"
#include "entities/effects/Lingering_Potion_Cloud.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using E=Status_Effect;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static std::string read(const fs::path&p){std::ifstream in(p);ck(bool(in),"saved village");return{std::istreambuf_iterator<char>(in),{}};}
static void row(std::ostream& out,uint64_t id,glm::vec3 pos,float hp,const std::string& effects="",const char* curse=""){
    out<<"R "<<id<<' '<<pos.x<<' '<<pos.y<<' '<<pos.z<<" 3 0 0 0 0 0 0 0 0 600 "<<hp<<" 0 "<<std::quoted(effects)<<curse<<'\n';
}
static void native(Chunk_Manager& chunks){
    Status_Effects old;old.apply(E::Poison,20,1);old.apply(E::Regeneration,20,1);old.apply(E::Weakness,20,0);old.update(1.5f);
    std::ostringstream rows;rows<<"VILLAGE_1 100\n";
    row(rows,41,{6.5f,705,8.5f},14,old.serialize()," curse 1 0");
    row(rows,42,{16.5f,705,8.5f},10,"","");
    row(rows,43,{26.5f,705,8.5f},12,old.serialize()," curse 2 0.15 paid");
    Village_System v;v.deserialize(rows.str());const auto* c=v.boat_resident(41);const auto* h=v.boat_resident(42);const auto* cure=v.boat_resident(43);
    ck(c&&h&&cure&&c->cursed()&&cure->cursed()&&!h->cursed(),"three durable identities");
    ck(!c->effects.has(E::Poison)&&!c->effects.has(E::Regeneration)&&c->effects.has(E::Weakness),"legacy curse effects filtered, weakness preserved");
    auto splash=[&](const auto* r,B potion){return v.splash_potion(r->mob.get_position()+glm::vec3(0,.8f,0),1,*potion_of(potion),{});};
    ck(splash(c,B::Potion_Poison_II)==0&&splash(c,B::Potion_Regeneration_II)==0,"immune timed splash");
    ck(splash(c,B::Harming_Splash)==1&&c->health==18,"harm heals cursed");
    ck(splash(c,B::Healing_Splash)==1&&c->health==12,"healing harms cursed");
    ck(splash(h,B::Harming_Splash)==1&&h->health==4,"harm injures healthy");
    ck(splash(h,B::Healing_Splash)==1&&h->health==8,"healing heals healthy");
    ck(splash(h,B::Potion_Poison)==1&&h->effects.has(E::Poison),"normal poison accepted");
    Lingering_Potion::Cloud cloud;cloud.center=c->mob.get_position()+glm::vec3(0,.7f,0);cloud.effect=*potion_of(B::Harming_Splash);cloud.age=10;
    ck(v.apply_instant_cloud(cloud,[](auto,auto){return true;})==1&&c->health==12+instant_health_delta(cloud.effect,true,Instant_Brews::cloud_strength),"cloud positive inversion");
    // Exact formula uses undead heal magnitude, not living damage magnitude.
    Mob_Nav::System nav;unsigned recovered=0;
    for(int i=0;i<3;++i){auto result=v.tick(.05f,{16.5f,705,20.5f},true,chunks,nav,{},[](auto,float,float){return false;});recovered+=result.recovered;}
    ck(recovered==1&&!cure->cursed()&&cure->effects.accepts_timed(E::Poison)&&cure->effects.accepts_timed(E::Regeneration),"cure removes intrinsic immunity exactly once");
    ck(splash(cure,B::Potion_Regeneration)==1&&cure->effects.has(E::Regeneration),"healthy restored resident accepts new effect");
    const auto data=v.serialize();Village_System reopened;reopened.deserialize(data);
    ck(reopened.boat_resident(41)->cursed()&&!reopened.boat_resident(41)->effects.accepts_timed(E::Poison)&&
       !reopened.boat_resident(43)->cursed()&&reopened.boat_resident(43)->effects.has(E::Regeneration),"state-derived immunity reopens correctly");
    std::cout<<"PASS cursed timed immunity, inversion, cure, normal effects and save.\n";
}
struct Case{int x,z;uint64_t id;float hp;bool cursed;B potion;float expected;};
static const Case cases[]{
 {6,8,41,14,true,B::Potion_Poison_II,14},
 {16,8,42,14,true,B::Potion_Regeneration_II,14},
 {26,8,43,10,true,B::Harming_Splash,14},
 {6,20,44,14,true,B::Healing_Splash,8},
 {16,20,45,20,false,B::Harming_Splash,14},
 {26,20,46,10,false,B::Healing_Splash,14}
};
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"mode assets");const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="verify"){
        Village_System v;v.deserialize(read(root/"villagers.txt"));
        for(auto c:cases){const auto* r=v.boat_resident(c.id);ck(r&&r->cursed()==c.cursed&&r->health==c.expected,"exact actual resident HP and curse");
            if(c.cursed)ck(!r->effects.has(E::Poison)&&!r->effects.has(E::Regeneration),"no forbidden saved slots");
            std::cout<<"Resident "<<c.id<<" HP "<<r->health<<"\n";}
    }else{
        ck(fs::create_directories(root),"fresh fixture");
        World_Settings s;s.name="Cursed resident potions";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=27.5f;s.day_time=.75f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(mode=="seed"){
            std::ofstream v(root/"villagers.txt");v<<"VILLAGE_1 100\n";
            for(auto c:cases){for(int x=c.x-1;x<=c.x+1;++x)for(int z=c.z-1;z<=c.z+1;++z)for(int h=1;h<=4;++h)if(x==c.x-1||x==c.x+1||z==c.z-1||z==c.z+1||h==4)b.set(x,h,z,B::Stone);
                row(v,c.id,{c.x+.5f,705,c.z+.5f},c.hp,"",c.cursed?" curse 1 0":"");}ck(bool(v),"actual village owners");
        }
        ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"floor");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(16,705,27);std::this_thread::sleep_for(std::chrono::milliseconds(5));}ck(w.is_chunk_loaded(0,22,0),"resident");
    if(mode=="native"){native(w);return 0;}
    for(auto c:cases){const glm::ivec3 p(c.x-1,706,c.z);if(mode=="seed"){ck(w.set_block_world(p.x,p.y,p.z,B::Copper_Dispenser,1),"device");auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e,"entity");e->slots[0]={c.potion,1};}else{auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e&&e->slots[0].is_empty(),"all six spent");}}
    if(mode=="seed")ck(w.save_all(),"devices");else std::cout<<"PASS actual cursed inversion, immunity and normal controls.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
