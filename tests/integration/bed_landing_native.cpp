#include "physics/Bed_Landing.h"
#include "world/blocks/Bed_Mechanics.h"
#include "entities/player/Player.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;const auto bed=static_cast<B>(420);ck(Bed_Mechanics::is_bed(bed),"bed registry");
    for(int z=0;z<32;++z)for(int x=0;x<32;++x)c.set(x,6,z,B::Stone);
    for(int z:{8,12,16,20}){
        c.set(12,7,z,bed);c.set_meta(12,7,z,Block_Meta::facing_east);c.set(13,7,z,bed);c.set_meta(13,7,z,Block_Meta::facing_east|Bed_Mechanics::kHead);
    }
    // Another full block touching part of the footprint must take priority.
    c.set(11,7,16,B::Stone);
    c.set(12,9,20,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"fixture");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(10,10,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    struct Result{int harm;float y,v;};
    const auto land=[&](glm::vec3 at,bool crouch){
        Player p;p.set_fall_damage_enabled(true);p.set_position(at);const auto initial=p.get_health();bool falling=false;
        for(int i=0;i<360;++i){p.set_movement_input({0,0,false,crouch},{1,0,0},{0,0,1});p.update(1.f/60.f,w);
            if(p.get_velocity().y<-.2f)falling=true;
            if(falling&&(p.is_on_ground()||p.get_velocity().y>0.f))return Result{initial-p.get_health(),p.get_position().y,p.get_velocity().y};
        }
        throw std::runtime_error("landing missing");
    };
    const auto stone=land({8.5f,17.f,8.5f},false);
    const auto b=land({12.5f,17.5625f,8.5f},false);
    const auto sneak=land({13.5f,17.6875f,12.5f},true);
    const auto mixed=land({12.04f,18.f,16.5f},false);
    const auto hidden=land({12.5f,20.f,20.5f},false);
    std::cout<<"stone "<<stone.harm<<" y="<<stone.y<<" bed "<<b.harm<<" y="<<b.y<<" rebound="<<b.v<<" sneak "<<sneak.harm<<" y="<<sneak.y<<" rebound="<<sneak.v<<" mixed="<<mixed.harm<<" y="<<mixed.y<<" hidden="<<hidden.harm<<" y="<<hidden.y<<'\n';
    ck(stone.harm>=10&&b.harm>0&&b.harm<=stone.harm*.6f&&sneak.harm==b.harm,"half damage independent of crouch");
    ck(std::abs(b.y-7.5635f)<.003f&&std::abs(sneak.y-7.6885f)<.003f&&b.v>5.f&&sneak.v==0.f,"real mattress height and crouch blocks bounce");
    ck(mixed.y>=7.99f&&mixed.v==0.f&&hidden.y>=9.99f&&hidden.v==0.f,"higher solid wins");
    std::cout<<"PASS actual bed bounce, crouch, mixed support, buried bed\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
