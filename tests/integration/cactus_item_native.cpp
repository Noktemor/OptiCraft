// Actual Crop_Manager, world edits and physical drops.
#include "entities/items/Dropped_Item.h"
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
    for(int x=5;x<23;++x)for(int y=240;y<245;++y)for(int z=7;z<10;++z)set({x,y,z},B::Air);
    set({8,240,8},B::Cactus);set({12,240,8},B::Cactus);set({16,240,8},B::Cactus);set({20,240,8},B::Stone);
    Dropped_Item_Manager drops;
    drops.spawn({B::Dirt,1},{8.5f,240.3f,8.5f},{0,0,0},0);
    drops.spawn({B::Sand,2},{12.5f,242.f,8.5f},{0,-2,0},0);
    drops.spawn({B::Stick,3},{14.5f,240.5f,8.5f},{8,0,0},0);
    drops.spawn({B::Stone,4},{20.5f,242.f,8.5f},{0,-2,0},0);
    drops.spawn({B::Sun_Halo,1},{16.5f,240.3f,8.5f},{0,0,0},0);
    drops.spawn({B::Dirt,7},{100000.5f,240.f,100000.5f},{0,0,0},0);
    // A physical floor keeps the lateral item level until it hits the cactus.
    for(int x=14;x<=16;++x)set({x,239,8},B::Stone);
    for(int i=0;i<90;++i)drops.update(1.f/60.f,w,{0,240,0},1.8f,nullptr,{});
    auto count=[&](B b){int n=0;for(auto& item:drops.get_items())if(item.stack.type==b)n+=item.stack.count;return n;};
    ck(count(B::Dirt)==7,"embedded stack destroyed but absent section untouched");
    ck(count(B::Sand)==0,"falling stack destroyed");
    ck(count(B::Stick)==0,"side collision destroyed");
    ck(count(B::Stone)==4,"stone control unchanged");
    ck(count(B::Sun_Halo)==1,"original protected halo preserved");
    std::cout<<"PASS embedded, falling and lateral cactus collision; ordinary floor, unavailable section and protected halo preserved\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
