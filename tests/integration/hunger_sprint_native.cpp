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
        set({x,239,z},B::Stone);
        for(int y=240;y<243;++y)set({x,y,z},B::Air);
    }
    auto run=[&](int food,bool survival,bool sprint,bool flying=false){
        Player p;p.set_hunger_enabled(survival);p.set_position({5.5f,240.f,10.5f});
        ck(p.restore_vitals({20,food,0,0,0,0,0}),"vitals");
        auto tick=[&](float forward,bool boost){p.set_movement_input({forward,0,false,false,boost},{1,0,0},{0,0,1});p.update(1.f/60.f,w);};
        for(int i=0;i<10;++i)tick(0,false);
        ck(p.is_on_ground(),"ground ready");
        if(flying)p.set_flying(true);
        const float before=p.get_position().x;
        for(int i=0;i<(flying?1:60);++i)tick(1,sprint);
        return std::pair(p.get_position().x-before,p.vitals_snapshot().exhaustion);
    };
    auto walk=run(6,true,false),hungry=run(6,true,true),empty=run(0,true,true),fed=run(7,true,true),creative=run(0,false,true);
    ck(std::abs(hungry.first-walk.first)<.001f&&std::abs(empty.first-walk.first)<.001f,"no sprint at zero or six food");
    ck(std::abs(hungry.second-walk.second)<.001f&&std::abs(empty.second-walk.second)<.001f,"no sprint exhaustion when denied");
    ck(fed.first>walk.first*1.2f&&fed.second>walk.second*4.f,"seven food permits full sprint");
    ck(std::abs(creative.first-fed.first)<.001f&&creative.second==0.f,"creative bypass");
    auto low_fly=run(0,true,true,true),high_fly=run(20,true,true,true);
    ck(low_fly.first>1.f&&std::abs(low_fly.first-high_fly.first)<.001f,"flight boost unchanged");
    auto jump=[&](int food,bool sprint){
        Player p;p.set_hunger_enabled(true);p.set_position({5.5f,240.f,10.5f});
        ck(p.restore_vitals({20,food,0,0,0,0,0}),"jump vitals");
        for(int i=0;i<10;++i){p.set_movement_input({0,0,false,false,false},{1,0,0},{0,0,1});p.update(1.f/60.f,w);}
        ck(p.is_on_ground(),"jump grounded");
        p.set_movement_input({1,0,true,false,sprint},{1,0,0},{0,0,1});p.update(1.f/60.f,w);
        ck(!p.is_on_ground()&&p.get_position().y>240.f,"actual jump");
        return p.vitals_snapshot().exhaustion;
    };
    auto normal_jump=jump(20,false),hungry_jump=jump(6,true),sprint_jump=jump(7,true);
    ck(std::abs(normal_jump-.05f)<.01f&&std::abs(hungry_jump-normal_jump)<.01f&&std::abs(sprint_jump-.20f)<.01f,"actual jump exhaustion");
    std::cout<<"PASS jump costs "<<normal_jump<<"/"<<hungry_jump<<"/"<<sprint_jump<<".\n";
    std::cout<<"PASS live motion: walk "<<walk.first<<", hunger-six "<<hungry.first<<", food-seven "<<fed.first<<", creative "<<creative.first<<", flight step "<<low_fly.first<<" blocks.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
