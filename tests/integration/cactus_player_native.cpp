// Actual Crop_Manager, world edits and physical drops.
#include "utils/configs/Config_Player.h"
#include "entities/player/Player.h"
#include "entities/effects/Environment_Damage.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    auto set=[&](V q,B b){if(w.get_block_world(q.x,q.y,q.z)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    for(int x=4;x<20;++x)for(int z=5;z<13;++z){set({x,239,z},B::Stone);for(int y=240;y<244;++y)set({x,y,z},B::Air);}
    for(int y=240;y<243;++y){set({11,y,8},B::Cactus);set({11,y,11},B::Stone);}
    Player player;player.set_fall_damage_enabled(true);player.set_position({6.5f,240.f,8.5f});
    int hits=0,max_before=player.get_health();bool gap_hit=false;
    for(int i=0;i<180;++i){
        player.set_movement_input({1.f,0.f,false,false},{1,0,0},{0,0,1});player.update(1.f/60.f,w);
        if(player.cactus_pulse(1.f/60.f,w,true,i%60==0)){
            if(!Environment_Damage::cactus_body(w,player.get_position(),Config::player_width*.5f,player.get_height()))gap_hit=true;
            ++hits;player.take_damage(1);
        }
    }
    ck(hits>=1&&hits<=3,"walking into cactus damages with cooldown");
    ck(gap_hit,"failed movement records real contact even with final-body gap");
    ck(player.get_health()==max_before-hits,"real player HP");
    player.set_position({6.5f,240.f,11.5f});player.reset_cactus_contact();
    for(int i=0;i<180;++i){
        player.set_movement_input({1.f,0.f,false,false},{1,0,0},{0,0,1});player.update(1.f/60.f,w);
        ck(!player.cactus_pulse(1.f/60.f,w,true,i%60==0),"ordinary stone collision safe");
    }
    player.set_position({6.5f,240.f,8.5f});player.reset_cactus_contact();
    for(int i=0;i<180;++i){
        player.set_movement_input({1.f,0.f,false,false},{1,0,0},{0,0,1});player.update(1.f/60.f,w);
        ck(!player.cactus_pulse(1.f/60.f,w,false,i%60==0),"creative hazard disabled");
    }
    std::cout<<"PASS survival walking collision hits="<<hits<<", actual HP, gap, ordinary stone and disabled contact\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
