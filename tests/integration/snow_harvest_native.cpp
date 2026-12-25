// Actual Crop_Manager, world edits and physical drops.
#include "world/blocks/Snow_Layers.h"
#include "world/crafting/Recipe.h"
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
    const V p{8,240,8};
    for(int i=0;i<8;++i){
        const auto h=Snow_Layers::harvest(Snow_Layers::block,uint8_t(i),true,false);
        ck(h.balls*2+h.layers==i+1&&h.blocks==0,"mass preserved");
        const auto silk=Snow_Layers::harvest(Snow_Layers::block,uint8_t(i),true,true);
        ck(silk.layers==i+1&&!silk.balls,"silk preserves all layers");
        const auto bare=Snow_Layers::harvest(Snow_Layers::block,uint8_t(i),false,false);
        ck(!bare.layers&&!bare.balls&&!bare.blocks,"bare hand no loot");
    }
    const auto full=Snow_Layers::harvest(B::Snow_Block,0,true,false);
    ck(full.balls==4&&!full.layers&&!full.blocks,"full block four balls");
    ck(Snow_Layers::harvest(B::Snow_Block,0,true,true).blocks==1,"silk full block");
    ck(w.set_block_world(p.x,p.y,p.z,Snow_Layers::block,4),"five layer fixture");
    const auto loot=Snow_Layers::harvest(Snow_Layers::block,4,true,false);
    std::vector<Item_Stack> chosen{{B::Snowball,loot.balls},{Snow_Layers::block,loot.layers}};
    Dropped_Item_Manager drops;std::function<void()> publish;
    ck(drops.prepare_player_drops(p,B::Air,false,0,chosen,publish),"reserve physical loot");
    ck(drops.get_items().empty(),"not published before edit");
    ck(w.set_plant_block_world(p,B::Air,0),"actual world removed");publish();publish();
    int balls=0,layers=0;
    for(auto& d:drops.get_items()){if(d.stack.type==B::Snowball)balls+=d.stack.count;if(d.stack.type==Snow_Layers::block)layers+=d.stack.count;}
    ck(balls==2&&layers==1,"exact physical loot once");
    std::array<Item_Stack,9> grid{};
    grid[0]={B::Snowball,1};grid[1]={B::Snowball,1};grid[3]={B::Snowball,1};grid[4]={B::Snowball,1};
    const auto* recipe=Recipe_Registry::get_instance().match(grid);
    ck(recipe&&recipe->output_type==B::Snow_Block&&recipe->output_count==1,"actual 2x2 recipe");
    std::cout<<"PASS physical five-layer loot, full block four balls, silk, bare hand, all eight masses, actual recipe\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
