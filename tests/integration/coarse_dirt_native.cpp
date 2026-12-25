#include "world/crafting/Coarse_Dirt.h"
#include "world/crafting/Soil_Cover.h"
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Sapling_Manager.h"
#include "world/crafting/Recipe.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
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
    const B coarse=Soil_Blocks::coarse_dirt;
    ck(get_block_props(coarse).is_solid&&get_block_props(coarse).is_opaque,"soil solid");
    for(bool mirror:{false,true}){
        std::array<Item_Stack,9> grid{};
        grid[0]=grid[4]={mirror?B::Gravel:B::Dirt,1};
        grid[1]=grid[3]={mirror?B::Dirt:B::Gravel,1};
        const auto* r=Recipe_Registry::get_instance().match(grid);
        ck(r&&r->output_type==coarse&&r->output_count==4,"actual checkerboard recipe yields four blocks");
    }
    Dropped_Item_Manager drops;std::function<void()> publish;
    ck(drops.prepare_player_drops({0,0,0},coarse,true,0,{},publish),"loot prepare");publish();publish();
    ck(drops.get_items().size()==1&&drops.get_items()[0].stack.type==coarse&&drops.get_items()[0].stack.count==1,"one soil drop");
    ck(Sapling_Manager::can_grow_on(coarse),"saplings accept coarse ground");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    const V p{8,240,8},up{0,1,0},left{-1,0,0};
    auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident");
    auto get=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
    auto set=[&](V p,B b){if(get(p)!=b)ck(w.set_block_world(p.x,p.y,p.z,b),"fixture write");};
    set(p,coarse);set(p+up,B::Stone);
    ck(!Coarse_Dirt::till(w,p)&&get(p)==coarse,"covered no edit");
    set(p+up,B::Air);set(p+left,B::Grass);set(p+left+up,B::Air);set(p+V(0,1,1),B::Glowstone);
    end=std::chrono::steady_clock::now()+35s;
    do{w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}while(!w.light_stable_for_simulation()&&std::chrono::steady_clock::now()<end);
    ck(w.light_stable_for_simulation(),"resolved light");
    ck(!Soil_Cover::step(w,p+left,p)&&get(p)==coarse,"no grass spread to coarse dirt");
    ck(!Coarse_Dirt::till(w,{100000,240,100000}),"unloaded no edit");
    ck(Coarse_Dirt::till(w,p)&&get(p)==B::Dirt,"first hoe loosens dirt only");
    Crop_Manager crops;
    ck(crops.till_world(p,B::Farmland,w,false)&&get(p)==B::Farmland,"second normal hoe creates farmland");
    std::cout<<"PASS both recipes, drop, sapling substrate, coarse soil blocks grass, first/second hoe transformations\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
