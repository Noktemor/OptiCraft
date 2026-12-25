#include "physics/Fire_Simulation.h"
#include "core/game/World_Game_Rules.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(path),"fresh root");
    World_File f(path/"world.json");World_Settings s;s.generation_algorithm=9;s.seed=31337;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    const glm::ivec3 a{8,7,8},b{16,7,8};
    c.set(8,6,8,B(57));c.set(7,7,8,B(57));
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"seed platform");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    for(int n=0;n<1500&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(12,7,12);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    Fire_Simulation fire;ck(fire.ignite(a,w)&&fire.ignite(b,w),"manual ignition");
    auto snapshot=[&]{std::ostringstream out;fire.save(out);return out.str();};
    const auto initial=snapshot();unsigned wet_checks=0;
    for(int n=0;n<400;++n)ck(!fire.tick(.25f,w,[&](glm::ivec3){++wet_checks;return true;},false),"frozen tick");
    ck(snapshot()==initial&&wet_checks==0,"unchanged timers and no automatic rain/spread");
    ck(w.get_block_world(a.x,a.y,a.z)==B::Fire&&w.get_block_world(b.x,b.y,b.z)==B::Fire,"flames stay");
    ck(fire.extinguish(a,w)&&w.get_block_world(a.x,a.y,a.z)==B::Air,"explicit extinguish permitted");
    for(int n=0;n<4;++n)fire.tick(.25f,w,[](glm::ivec3){return true;},true);
    ck(w.get_block_world(b.x,b.y,b.z)==B::Air&&snapshot().empty(),"normal rain immediately resumes");
    ck(fire.ignite(b,w)&&w.set_block_world(b.x,b.y,b.z,B::Air),"external block edit");
    for(int n=0;n<4;++n)fire.tick(.25f,w,[](glm::ivec3){return false;},false);
    ck(snapshot().empty(),"stale fire removed even while frozen");
    std::cout<<"PASS 100 simulated frozen seconds, manual ignition/extinguish, resumed rain and stale-record cleanup.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
