#include "entities/hostile/Spider_Climb.h"
#include "entities/hostile/Hostile_Mob.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <filesystem>
#include <chrono>
#include <iostream>
#include <thread>
#include <stdexcept>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static Hostile_Context chase(glm::vec3 target){Hostile_Context c;c.player_position=target;c.player_seen=true;c.player_alive=true;c.player_targetable=true;return c;}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.name="climbing";s.seed=12345;s.generation_algorithm=9;ck(f.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",12345,Dimension_Id::Superflat);gen->set_generation_algorithm(9);
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z){
        grid.set(x,6,z,B::Stone);
        if(x>=10)for(int y=7;y<=11;++y)grid.set(x,y,z,B::Stone);
    }
    // Low overhang directly before the wall, independent test lane.
    for(int z=23;z<=25;++z)grid.set(9,9,z,B::Stone);
    ck(f.save_chunk(0,0,0,gen->get_storage_key(),grid)&&f.flush_chunks(gen->get_storage_key()),"section");
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(f,gen->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto until=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){w.update_player_position(10,9,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"loaded");
    auto pure=Spider_Climb::wall({9.5f,10.f,12.5f},.9f,.8f,{1,0,0},[](glm::ivec3 p){return p==glm::ivec3(10,10,12);});
    ck(pure&&pure->x==1,"positive wall detected");
    ck(!Spider_Climb::wall({9.5f,10.f,12.5f},.9f,.8f,{1,0,0},[](auto){return false;}),"air isn't a wall");
    const auto run=[&](Hostile_Kind kind,float z,bool climb,bool nav_enabled){
        Hostile_Mob mob(kind,"climb fixture",{7.5f,7.001f,z},2,false);
        auto ctx=chase({13.5f,12.001f,z});Mob_Nav::System nav;
        float top=7.f;const float hp=mob.get_health();
        for(int i=0;i<140;++i){
            if(nav_enabled)nav.tick(w,ctx.player_position);
            mob.update(.05f,w,ctx,nav_enabled?&nav:nullptr);
            top=std::max(top,mob.get_position().y);
            if(nav_enabled)std::this_thread::sleep_for(1ms);
        }
        const auto p=mob.get_position();std::cout<<"kind="<<int(kind)<<" nav="<<nav_enabled<<" top="<<top<<" x="<<p.x<<" y="<<p.y<<" hp="<<mob.get_health()<<'\n';
        if(climb)ck(top>=11.99f&&p.x>10.5f&&p.y>=11.99f&&mob.get_health()==hp,"climber crossed the wall safely");
        else ck(top<9.f&&p.x<10.f,"ordinary or ceiling control did not climb");
    };
    run(Hostile_Kind::Spider,8.5f,true,false);
    run(Hostile_Kind::MineSpinner,12.5f,true,false);
    run(Hostile_Kind::Spider,16.5f,true,true);
    run(Hostile_Kind::Zombie,20.5f,false,false);
    run(Hostile_Kind::Spider,24.5f,false,false);
    Hostile_Mob released(Hostile_Kind::Spider,"lost contact",{7.5f,7.001f,4.5f},2,false);auto ctx=chase({13.5f,12.001f,4.5f});
    for(int i=0;i<33;++i)released.update(.05f,w,ctx);
    const auto before=released.get_position();
    ck(before.y>8.f&&before.y<11.8f,"spider on real wall before removal");
    for(int x=10;x<=15;++x)for(int z=2;z<=6;++z)for(int y=7;y<=11;++y)ck(w.set_block_world(x,y,z,B::Air),"remove wall");
    for(int i=0;i<25;++i)released.update(.05f,w,ctx);
    ck(released.get_position().y<before.y-.5f,"removed wall does not sustain climbing");
    std::cout<<"PASS real spiders, navigation, ceiling, zombie and wall removal\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
