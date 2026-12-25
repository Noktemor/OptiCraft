#include "mobs/Mobs_Update.h"
#include "entities/hostile/Witch_Attack.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;namespace W=Wild_Mob_Save;namespace A=Witch_Attack;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static std::string actor(Hostile_Kind k){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(k);r.position={10.5f,705,10.5f};r.hp=hostile_stats(k).max_health;r.custom_name="Potion Witch";
    std::ostringstream out;out<<W::magic<<'\n';W::write(out,r);return out.str();
}
static void rules(){
    ck(A::select({36,20,false,false,false})==B::Potion_Slowness,"distance threshold");
    ck(A::select({35.99f,20,false,false,false})==B::Potion_Poison,"poison below threshold");
    ck(A::select({49,20,true,false,false})==B::Potion_Poison,"no slow renewal");
    ck(A::select({9,8,true,true,false})==B::Weakness_Splash,"weak after poison");
    ck(A::select({9,7,false,false,false})==B::Weakness_Splash,"low HP");
    ck(A::select({9,20,true,true,true})==B::Harming_Splash,"all statuses");
    ck(A::select({9.01f,7,false,false,false})==B::Harming_Splash,"weak range");
}
static void shot(Chunk_Manager& w,A::Target target,B expected,Hostile_Kind kind=Hostile_Kind::Witch){
    Mobs_Update mobs;mobs.set_hostiles_enabled(true);std::istringstream in(actor(kind));mobs.load_wild(in);Dropped_Item_Manager drops;
    Mob_Player_View view;view.position={10.5f+std::sqrt(target.distance2),705,10.5f};view.overworld=true;view.survival=true;view.health=target.health;view.slowed=target.slowed;view.poisoned=target.poisoned;view.weakened=target.weakened;
    for(unsigned i=0;i<220;++i){
        const auto r=mobs.update_tick(.05f,view,w,drops);
        if(!r.witch_throws.empty()){ck(r.witch_throws.size()==1&&r.witch_throws.front().type==expected,"actual emitted projectile");return;}
    }
    throw std::runtime_error("no projectile from production owner");
}
static Status_Effect expected_effect(const std::string& mode){
    if(mode.find("slow")!=std::string::npos)return Status_Effect::Slowness;
    if(mode.find("poison")!=std::string::npos)return Status_Effect::Poison;
    return Status_Effect::Weakness;
}
int main(int argc,char**argv)try{
    rules();ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argc==2?"native":argv[1];const std::filesystem::path root=argv[argc-1];
    if(mode.starts_with("verify")){
        World_File file(root/"world.json");World_Settings s;ck(file.load(s),"saved settings");
        Status_Effects e;ck(e.deserialize(s.player_effects)&&e.has(expected_effect(mode)),"actual effect in player snapshot");
        std::ifstream in(root/"wild_mobs.txt");W::Store store;ck(bool(in),"saved attacker");store.load(in);unsigned count=0;
        store.each([&](const auto&r){if(r.custom_name=="Potion Witch"){ck(r.kind==unsigned(Hostile_Kind::Witch)&&r.hp==hostile_stats(Hostile_Kind::Witch).max_health,"witch unaffected by own splash");++count;}});
        ck(count==1,"one existing witch");std::cout<<"PASS saved player effect and original witch.\n";return 0;
    }
    ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Witch attack";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=mode=="seed-slow"?17.5f:mode=="seed-poison"?15.5f:13.f;s.player_y=705;s.player_z=10.5f;
    if(mode=="seed-weak"||mode=="seed-harm"){
        Status_Effects e;e.apply(Status_Effect::Poison,60.f,0);
        if(mode=="seed-harm")e.apply(Status_Effect::Weakness,60.f,0);
        s.player_effects=e.serialize();
    }
    ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"fixture");
    if(mode.starts_with("seed")){std::ofstream out(root/"wild_mobs.txt");out<<actor(Hostile_Kind::Witch);ck(bool(out),"seed witch");std::cout<<"PASS seeded full-health witch and target state.\n";return 0;}
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(16.5f,705,10.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    shot(w,{49,20,false,false,false},B::Potion_Slowness);
    shot(w,{25,20,false,false,false},B::Potion_Poison);
    shot(w,{6.25f,20,false,true,false},B::Weakness_Splash);
    shot(w,{6.25f,20,false,true,true},B::Harming_Splash);
    shot(w,{16,20,false,false,false},B::Arrow,Hostile_Kind::Skeleton);
    std::cout<<"PASS four actual witch projectile selections and unchanged skeleton arrow.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
