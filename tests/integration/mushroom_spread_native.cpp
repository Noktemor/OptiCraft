// Actual Crop_Manager, world edits and physical drops.
#include "world/crafting/Mushroom_Spread.h"
#include "world/crafting/Crop_Manager.h"
#include <set>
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
    const V p{8,240,8},up{0,1,0};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture edit");};
    for(int z=2;z<=14;++z)for(int x=2;x<=14;++x){set({x,239,z},Mushroom_Growth::mycelium);set({x,240,z},B::Air);}
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={B::Mushroom,2};
    ck(inv.use_selected_after_commit(B::Mushroom,[&]{return Mushroom_Spread::plant(w,p,B::Mushroom);})&&get(p)==B::Mushroom&&hand->count==1,"mycelium planting and payment");
    ck(!inv.use_selected_after_commit(B::Mushroom,[&]{return Mushroom_Spread::plant(w,p,B::Mushroom);})&&hand->count==1,"occupied planting unchanged");
    const V occupied=p+V(2,0,2);set(occupied,B::Stone);
    ck(!Mushroom_Spread::spread(w,p,occupied)&&get(occupied)==B::Stone,"existing block untouched");
    ck(!Mushroom_Spread::spread(w,p,p+V(3,0,0)),"bounded offset");
    const V bad=p+V(-2,0,-2);set(bad-up,B::Moss);
    ck(!Mushroom_Spread::spread(w,p,bad)&&get(bad)==B::Air,"invalid substrate");
    ck(!inv.use_selected_after_commit(B::Mushroom,[&]{return Mushroom_Spread::plant(w,bad,B::Mushroom);})&&hand->count==1,"decorative moss cannot support or consume");
    for(auto d:{V(1,0,0),V(-1,0,0),V(0,0,1),V(0,0,-1)}){
        ck(Mushroom_Spread::spread(w,p,p+d)&&get(p+d)==B::Mushroom,"same species spreads on mycelium");
    }
    ck(!Mushroom_Spread::spread(w,p,p+V(2,0,0))&&get(p+V(2,0,0))==B::Air,"density cap five");
    const V brown=p+V(2,0,-2),target=brown+V(1,0,0);
    set(brown,B::Brown_Mushroom);
    ck(Mushroom_Spread::spread(w,brown,target)&&get(target)==B::Brown_Mushroom,"separate brown density");
    ck(!Mushroom_Spread::spread(w,{100000,240,100000},{100001,240,100000}),"unknown source");
    // Also exercise the production paced discovery path, not just its helper.
    for(int z=2;z<=14;++z)for(int x=2;x<=14;++x)
        if(Mushroom_Growth::small(get({x,240,z})))set({x,240,z},B::Air);
    const V wild{24,240,24};
    for(int z=19;z<=29;++z)for(int x=19;x<=29;++x){set({x,239,z},Soil_Blocks::podzol);set({x,240,z},B::Air);}
    set(wild,B::Brown_Mushroom);
    auto population=[&]{int n=0;for(int x=-2;x<=2;++x)for(int z=-2;z<=2;++z)if(get(wild+V(x,0,z))==B::Brown_Mushroom)++n;return n;};
    Crop_Manager crops;
    for(int i=0;i<27*2000&&population()==1;++i)crops.discover_stack_plants(.25f,w,wild);
    ck(population()>=2,"actual discovery spread in exact world");
    std::cout<<"PASS actual small mushroom spread, density five, separate species, substrate/obstruction/unknown controls and paced discovery\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
