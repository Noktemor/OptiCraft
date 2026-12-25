// Actual Crop_Manager, world edits and physical drops.
#include "rendering/weather/Rain_Visual.h"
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
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);g->set_biome(Biome_Id::Snowy_Taiga);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    ck(w.set_block_world(8,240,8,B::Stone),"exact floor");
    bool solid=false,snow=false;std::optional<int> floor;
    auto deadline=std::chrono::steady_clock::now()+35s;
    do{
        w.update_player_position(8,240,8);
        floor=w.rain_visual_floor(8,8,230,253,&solid,&snow);
        std::this_thread::sleep_for(5ms);
    }while(!floor&&std::chrono::steady_clock::now()<deadline);
    ck(floor==241&&solid&&snow,"cold exact column classified snow");
    ck(!w.rain_visual_floor(8,8,230,253,&solid),"legacy liquid-only call refuses cold");
    ck(w.set_block_world(8,246,8,B::Stone),"exact roof");
    floor=w.rain_visual_floor(8,8,230,253,&solid,&snow);
    ck(floor==247&&snow&&solid,"cold precipitation ends on actual roof");
    ck(!w.rain_visual_floor(100000,100000,230,253,&solid,&snow),"unloaded column not particles");
    std::cout<<"PASS exact cold precipitation floor, roof, legacy rain-only and unloaded controls\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
