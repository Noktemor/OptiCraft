// Actual Crop_Manager, world edits and physical drops.
#include "world/decoration/Snowfall.h"
#include <set>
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
    const V p{8,240,8},hot{12,240,8},water{16,240,8},roof{20,240,8};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    for(auto q:{p,hot,water,roof}){set(q,B::Stone);set(q+V(0,1,0),B::Air);}
    set(hot+V(1,1,0),B::Glowstone);set(water,B::Water);set(roof+V(0,5,0),static_cast<B>(260));
    auto end2=std::chrono::steady_clock::now()+35s;
    bool solid=false,snow=false;
    do{w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    while((!w.block_light_stable_for_simulation()||!w.rain_visual_floor(8,8,230,253,&solid,&snow))&&std::chrono::steady_clock::now()<end2);
    ck(w.block_light_stable_for_simulation()&&snow&&solid,"exact cold resolved light");
    ck(!Snowfall::tick(w,0,false,p),"clear weather does nothing");
    ck(Snowfall::try_column(w,8,8,230,253)&&get(p+V(0,1,0))==Snow_Layers::block,"snow on actual open cold stone");
    ck(!Snowfall::try_column(w,8,8,230,253),"dusting not repeated into thick layer");
    ck(!Snowfall::try_column(w,12,8,230,253)&&get(hot+V(0,1,0))==B::Air,"high light prevents deposit");
    ck(!Snowfall::try_column(w,16,8,230,253)&&get(water)==B::Water,"liquid no deposit");
    ck(!Snowfall::try_column(w,20,8,230,253)&&get(roof+V(0,1,0))==B::Air,"roof protects floor; glass no support");
    ck(!Snowfall::try_column(w,100000,100000,230,253),"unloaded unavailable");
    std::set<std::pair<int,int>> sites;
    for(unsigned i=0;i<17*17;++i){auto q=Snowfall::sample(i*Snowfall::cadence,p);sites.emplace(q.x,q.y);}
    ck(sites.size()==17*17,"bounded full local sampler");
    std::cout<<"PASS snowfall on cold exposed stone, no repeated dusting, light/water/roof/unloaded/clear controls\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
