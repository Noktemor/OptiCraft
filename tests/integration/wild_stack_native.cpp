// Actual Crop_Manager, world edits and physical drops.
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Cactus_Rules.h"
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
    const V up{0,1,0},side{1,0,0},reed{8,240,8},dry{12,240,8},cactus{16,240,8},full{20,240,8};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    for(auto p:{reed,dry,cactus,full}){
        set(p-up,B::Sand);
        for(int j=0;j<5;++j){set(p+up*j,B::Air);for(auto d:Reed_Rules::sides)set(p+up*j+d,B::Air);}
        for(auto d:Reed_Rules::sides)set(p-up+d,B::Air);
    }
    set(reed-up+side,B::Water);set(reed,B::Reed);set(dry,B::Reed);
    set(cactus,B::Cactus);set(cactus+up,B::Cactus);
    for(int j=0;j<3;++j)set(full+up*j,B::Cactus);
    Crop_Manager crops;Dropped_Item_Manager drops;std::vector<V> changed;
    ck(!crops.reed_count()&&!crops.cactus_count(),"untracked wild");
    crops.discover_stack_plants(.25f,w,reed); // center section first
    ck(crops.reed_count()==1&&crops.cactus_count()==2,"only eligible columns enrolled");
    crops.update_reeds(120.f,w,drops,changed);crops.update_cacti(120.f,w,drops,changed);
    for(int j=0;j<27;++j)crops.discover_stack_plants(.25f,w,reed);
    ck(crops.reed_count()==1&&crops.cactus_count()==2,"rediscovery idempotent");
    crops.update_reeds(120.f,w,drops,changed);crops.update_cacti(120.f,w,drops,changed);
    ck(get(reed+up)==B::Reed&&get(cactus+up*2)==B::Cactus,"preserved timer and growth");
    ck(get(dry)==B::Reed&&get(dry+up)==B::Air&&get(full+up*3)==B::Air,"dry decorative and full-height controls");
    set(reed-up+side,B::Air);
    for(int j=0;j<4;++j)crops.update_reeds(.05f,w,drops,changed);
    ck(get(reed)==B::Air&&get(reed+up)==B::Air&&get(dry)==B::Reed,"grown wild support cascade, decorative retained");
    std::cout<<"PASS bounded wild discovery, wet reed, two-high cactus, dry/full controls, timer and cascade\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
