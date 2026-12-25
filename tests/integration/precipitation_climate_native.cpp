#include "world/decoration/Precipitation_Climate.h"
#include "entities/effects/Environment_Damage.h"
#include "world/crafting/Crop_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
static void scene(fs::path path,Biome_Id biome,bool liquid){
    fs::create_directories(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.biome=biome_name(biome);
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);g->set_biome(biome);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"exact world");
    const V p{8,240,8},roof{16,240,8},up{0,1,0};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    for(auto q:{p,roof}){set(q-up,B::Stone);set(q,B::Farmland);set(q+up,B::Air);}
    set(roof+V(0,4,0),static_cast<B>(260));
    end=std::chrono::steady_clock::now()+35s;
    do{w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    while((!w.precipitation_open_column(p+up)||w.precipitation_open_column(roof+up))&&std::chrono::steady_clock::now()<end);
    ck(w.precipitation_open_column(p+up)&&!w.precipitation_open_column(roof+up),"actual open and glass roof");
    ck(Precipitation_Climate::liquid_exposed(w,p+up)==liquid,"climate liquid exposure");
    ck(!Precipitation_Climate::liquid_exposed(w,roof+up),"roof liquid exposure");
    Crop_Manager crops;std::vector<V> changed;crops.register_farmland(p,false);crops.register_farmland(roof,false);
    crops.update(2.f,w,changed,true);
    ck(get(p)==(liquid?B::Farmland_Wet:B::Farmland),"actual rainfall hydration climate");
    ck(get(roof)==B::Farmland,"glass roof dry");
    ck(Environment_Damage::doused(w,{8.5f,241.f,8.5f},1.8f,true)==liquid,"same climate dousing");
    std::cout<<"PASS "<<biome_name(biome)<<" climate, open farmland, glass roof, dousing\n";
}
int main(int argc,char** argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto root=fs::absolute(argv[1]);ck(!fs::exists(root)&&fs::create_directories(root),"new fixture");
    fs::create_directory_symlink(fs::absolute("assets"),root/"assets");fs::current_path(root);
    scene(root/"warm",Biome_Id::Plains,true);
    scene(root/"cold",Biome_Id::Snowy_Taiga,false);
    scene(root/"dry",Biome_Id::Desert,false);
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
