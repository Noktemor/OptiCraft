// Actual Crop_Manager, world edits and physical drops.
#include "world/blocks/Snow_Layers.h"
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
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    set(p-up,B::Stone);set(p,Snow_Layers::block);
    Inventory inventory;inventory.set_mode(Game_Mode::Survival);
    auto* hand=inventory.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={Snow_Layers::block,7};
    auto read=[&](V q)->std::optional<B>{
        auto c=w.get_chunk_coords_for_world(q.x,q.y,q.z);
        if(!w.is_chunk_loaded(c.x,c.y,c.z))return {};
        return get(q);
    };
    auto stack=[&](V face,bool blocked,bool deny=false){
        return inventory.use_selected_after_commit(Snow_Layers::block,[&]{
            return Snow_Layers::stack(p,face,read,[&](V q){return w.get_block_meta_world(q.x,q.y,q.z);},
                [](B b){return get_block_props(b).is_solid;},[&](V){return blocked;},
                [&](V q,B b,uint8_t m){return !deny&&w.set_plant_block_world(q,b,m);});
        });
    };
    ck(!stack(p+V(1,0,0),false)&&hand->count==7,"side refused and no payment");
    ck(!stack(p+up,true)&&hand->count==7,"occupied refused");
    ck(!stack(p+up,false,true)&&hand->count==7,"commit refusal");
    set(p-up,B::Air);ck(!stack(p+up,false)&&hand->count==7,"unsupported refused");set(p-up,B::Stone);
    for(int n=2;n<=8;++n){
        ck(stack(p+up,false),"stack success");
        ck(hand->count==8-n,"one item per layer");
        if(n<8)ck(get(p)==Snow_Layers::block&&w.get_block_meta_world(p.x,p.y,p.z)==n-1,"exact layer state");
        else ck(get(p)==B::Snow_Block&&w.get_block_meta_world(p.x,p.y,p.z)==0,"eighth becomes solid block");
    }
    ck(!stack(p+up,false),"no free layer");
    std::cout<<"PASS 7 exact payments, intermediate layer states and eighth solid block; invalid/blocked/failed edits cost nothing\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
