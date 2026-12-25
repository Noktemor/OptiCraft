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
    const V p{6,240,6},flow{10,240,6},middle{14,240,6},hot{18,240,6},roof{22,240,6},up{0,1,0};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b,uint8_t m=0){if(get(q)!=b||w.get_block_meta_world(q.x,q.y,q.z)!=m)ck(w.set_block_world(q.x,q.y,q.z,b,m),"fixture write");};
    for(auto q:{p,flow,middle,hot,roof}){set(q-up,B::Stone);set(q,B::Water);set(q+up,B::Air);}
    set(flow,B::Water,2);
    for(auto d:{V(1,0,0),V(-1,0,0),V(0,0,1),V(0,0,-1)})set(middle+d,B::Water);
    set(hot+V(1,0,0),B::Glowstone);set(roof+V(0,4,0),B::Stone);
    auto end2=std::chrono::steady_clock::now()+35s;
    bool solid=false,snow=false;
    do{w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    while((!w.block_light_stable_for_simulation()||!w.rain_visual_floor(p.x,p.z,230,253,&solid,&snow))&&std::chrono::steady_clock::now()<end2);
    ck(w.block_light_stable_for_simulation()&&snow&&!solid,"exact cold liquid floor");
    auto freeze=[&](V q){return Snowfall::try_column(w,q.x,q.z,230,253,false,true);};
    ck(!freeze(flow)&&get(flow)==B::Water,"flow remains water");
    ck(!freeze(middle)&&get(middle)==B::Water,"lake interior remains until edge reaches it");
    ck(!freeze(hot)&&get(hot)==B::Water,"high block light protects");
    ck(!freeze(roof)&&get(roof)==B::Water,"roof protects");
    ck(!freeze({100000,240,100000}),"unloaded unknown");
    ck(freeze(p)&&get(p)==B::Ice,"exposed cold source freezes with precipitation off");
    ck(!freeze(p)&&get(p)==B::Ice,"ice not modified again");
    std::cout<<"PASS cold source freezing, clear conditions, flow/lake interior/light/roof/unloaded controls\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
