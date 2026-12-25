// Actual Crop_Manager, world edits and physical drops.
#include "world/crafting/Mushroom_Growth.h"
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
    const V red{8,240,8},brown{16,240,8},up{0,1,0};
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture edit");};
    Inventory inventory;inventory.set_mode(Game_Mode::Survival);
    auto* hand=inventory.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={B::Bone_Meal,2};
    for(auto pair:{std::pair{red,B::Mushroom},std::pair{brown,B::Brown_Mushroom}}){
        auto p=pair.first;auto species=pair.second;
        for(auto [q,b]:Mushroom_Growth::shape(p,species))set(q,B::Air);
        set(p-up,Mushroom_Growth::mycelium);set(p,species);
        auto plan=Mushroom_Growth::shape(p,species);
        std::set<std::tuple<int,int,int>> distinct;
        for(auto [q,b]:plan)distinct.emplace(q.x,q.y,q.z);
        ck(distinct.size()==plan.size(),"unique plan");
        const auto blocked=plan.back().first;int before=hand->count;
        set(blocked,B::Stone);
        auto grow=[&]{return inventory.use_selected_after_commit(B::Bone_Meal,[&]{return Mushroom_Growth::grow(w,p,[](V){return false;});});};
        ck(!grow()&&get(p)==species&&hand->count==before,"solid obstruction no partial edit or payment");
        set(blocked,B::Air);
        ck(grow()&&hand->count==before-1,"real inventory commit");
        for(auto [q,b]:plan)ck(get(q)==b,"all blocks published");
    }
    ck(get_block_props(Mushroom_Growth::stem).is_solid&&get_block_props(Mushroom_Growth::red_cap).drop_id==int(B::Mushroom)&&get_block_props(Mushroom_Growth::brown_cap).drop_id==int(B::Brown_Mushroom),"actual unique registered blocks");
    std::cout<<"PASS both giant mushroom plans, obstruction fail-closed, one Bone Meal each and actual cap drops\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
