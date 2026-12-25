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
    const V p{8,240,8},up{0,1,0},side{1,0,0};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    for(int i=0;i<5;++i){set(p+up*i,B::Air);for(auto d:Reed_Rules::sides)set(p+up*i+d,B::Air);}
    set(p-up,B::Dirt);
    Crop_Manager crops;Dropped_Item_Manager drops;std::vector<V> changed;
    Inventory inventory;inventory.set_mode(Game_Mode::Survival);
    auto* hand=inventory.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={B::Cactus,2};
    auto plant=[&]{return inventory.use_selected_after_commit(B::Cactus,[&]{return crops.plant_cactus_world(p,w);});};
    ck(!plant()&&hand->count==2,"dirt refused");
    set(p-up,B::Red_Sand);set(p+side,B::Stone);ck(!plant()&&hand->count==2,"side obstruction refused");
    set(p+side,B::Air);ck(plant()&&get(p)==B::Cactus&&hand->count==1,"red sand placement");
    crops.update_cacti(120.f,w,drops,changed);Crop_Manager reloaded;reloaded.deserialize(crops.serialize());
    ck(reloaded.cactus_count()==1,"saved timer");
    set(p+up+side,B::Stone);reloaded.update_cacti(240.f,w,drops,changed);ck(get(p+up)==B::Air,"blocked growth");
    set(p+up+side,B::Air);reloaded.update_cacti(120.f,w,drops,changed);ck(get(p+up)==B::Cactus,"second cell");
    reloaded.update_cacti(240.f,w,drops,changed);ck(get(p+up*2)==B::Cactus,"third cell");
    reloaded.update_cacti(240.f,w,drops,changed);ck(get(p+up*3)==B::Air,"natural cap3");
    ck(reloaded.plant_cactus_world(p+up*3,w),"manual fourth allowed");
    set(p+side,B::Stone);for(int i=0;i<6;++i)reloaded.update_cacti(.05f,w,drops,changed);
    for(int i=0;i<4;++i)ck(get(p+up*i)==B::Air,"obstruction cascade");
    auto count=[&]{int total=0;for(auto& item:drops.get_items())if(item.stack.type==B::Cactus)total+=item.stack.count;return total;};
    ck(count()==4&&reloaded.cactus_count()==0,"exact four drops");
    reloaded.update_cacti(1.f,w,drops,changed);ck(count()==4,"no duplicate");
    std::cout<<"PASS red sand, obstruction, timer reload, capped growth, taller manual stack, cascade four drops\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
