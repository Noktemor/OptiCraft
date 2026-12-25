// Actual Crop_Manager, world edits and physical drops.
#include "physics/Ice_Motion.h"
#include "world/blocks/Packed_Ice.h"
#include "world/crafting/Cactus_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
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
    for(int x=2;x<=29;++x)for(int z=5;z<=14;++z){
        set({x,239,z},z<=8?B::Ice:z<=11?B::Stone:Packed_Ice::block);
        for(int y=240;y<243;++y)set({x,y,z},B::Air);
    }
    auto run=[&](float z,bool sneak){
        Player p;p.set_fall_damage_enabled(true);p.set_position({5.5f,240.f,z});
        auto tick=[&](float forward,bool crouch){p.set_movement_input({forward,0,false,crouch},{1,0,0},{0,0,1});p.update(1.f/60.f,w);};
        for(int i=0;i<10;++i)tick(0,false);
        ck(p.is_on_ground(),"ground ready");
        for(int i=0;i<60;++i)tick(1,false);
        const auto release=p.get_position().x;
        for(int i=0;i<60;++i)tick(0,sneak);
        return p.get_position().x-release;
    };
    const float ice=run(6.5f,false),stone=run(10.5f,false),crouch=run(6.5f,true),packed=run(13.5f,false);
    ck(ice>.5f&&stone<.001f&&crouch<.001f&&std::abs(packed-ice)<.001f,"only ice coasts, crouch stops");
    std::cout<<"PASS actual release distances ice="<<ice<<" stone="<<stone<<" crouch="<<crouch<<" packed="<<packed<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
