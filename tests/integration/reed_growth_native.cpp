// Actual Crop_Manager, world edits and physical drops.
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Reed_Rules.h"
#include "world/crafting/Farming_Rules.h"
#include "world/chunks/Chunk.h"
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
    const V p{8,240,8},up{0,1,0},water=p-up+V(1,0,0);
    auto get=[&](V q){return w.get_block_world(q.x,q.y,q.z);};
    auto set=[&](V q,B b){if(get(q)!=b)ck(w.set_block_world(q.x,q.y,q.z,b),"fixture write");};
    set(p-up,B::Sand);for(int i=0;i<5;++i)set(p+up*i,B::Air);set(water,B::Air);
    for(auto d:Reed_Rules::sides)set(p-up+d,B::Air);
    Crop_Manager crops;Dropped_Item_Manager drops;std::vector<V> changed;
    Inventory inventory;inventory.set_mode(Game_Mode::Survival);
    auto* hand=inventory.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={B::Sugar_Cane,2};
    auto plant=[&]{return inventory.use_selected_after_commit(B::Sugar_Cane,[&]{return crops.plant_reed_world(p,w);});};
    ck(!plant()&&crops.reed_count()==0&&hand->count==2,"dry planting refused and item retained");
    set(water,B::Water);ck(plant()&&get(p)==B::Reed&&hand->count==1,"plant from cane on wet soil consumes exactly one");
    crops.update_reeds(120.f,w,drops,changed);auto state=crops.serialize();
    Crop_Manager reloaded;reloaded.deserialize(state);ck(reloaded.reed_count()==1,"growth timer restored");
    reloaded.update_reeds(120.f,w,drops,changed);ck(get(p+up)==B::Reed,"timer grows second cell");
    reloaded.update_reeds(240.f,w,drops,changed);ck(get(p+up*2)==B::Reed,"third cell");
    reloaded.update_reeds(240.f,w,drops,changed);ck(get(p+up*3)==B::Air,"natural cap3");
    ck(reloaded.plant_reed_world(p+up*3,w),"manual fourth allowed");
    reloaded.update_reeds(240.f,w,drops,changed);ck(get(p+up*4)==B::Air,"manual stack no further growth");
    set(water,B::Air);
    for(int i=0;i<6;++i)reloaded.update_reeds(.05f,w,drops,changed);
    for(int i=0;i<4;++i)ck(get(p+up*i)==B::Air,"water loss cascades cultivated column");
    int cane=0;for(auto& item:drops.get_items())if(item.stack.type==B::Sugar_Cane)cane+=item.stack.count;
    ck(cane==4&&reloaded.reed_count()==0,"exactly four original cane drops");
    reloaded.update_reeds(1.f,w,drops,changed);
    int again=0;for(auto& item:drops.get_items())if(item.stack.type==B::Sugar_Cane)again+=item.stack.count;
    ck(again==4,"no duplicate loot");
    for(auto ground:{Soil_Blocks::coarse_dirt,Soil_Blocks::podzol}){
        set(p-up,ground);set(water,B::Air);
        ck(!reloaded.plant_reed_world(p,w),"new dry soil refused");
        set(water,B::Water);
        ck(reloaded.plant_reed_world(p,w),"new wet soil accepted");
        reloaded.update_reeds(240.f,w,drops,changed);
        ck(get(p+up)==B::Reed,"grows on new soil");
        set(water,B::Air);
        for(int i=0;i<5;++i)reloaded.update_reeds(.05f,w,drops,changed);
        ck(get(p)==B::Air&&get(p+up)==B::Air&&reloaded.reed_count()==0,"new soil water loss");
    }
    // Exercise the actual mature-stem simulation, not just its soil predicate.
    for(auto ground:{Soil_Blocks::coarse_dirt,Soil_Blocks::podzol}){
        for(auto crop:{Crop_Kind::Pumpkin,Crop_Kind::Melon}){
            Crop_Manager garden;
            for(auto d:Reed_Rules::sides){set(p+d,B::Air);set(p-up+d,B::Stone);}
            const V fruit_pos=p+V(1,0,0);
            set(fruit_pos-up,ground);
            set(p-up,B::Farmland_Wet);
            set(p-up+V(2,0,0),B::Water);
            set(p,Crop_Manager::crop_block(crop,3));
            ck(Crop_Manager::is_mature(get(p)),"mature stem fixture");
            auto* chunk=w.get_chunk(c.x,c.y,c.z);
            ck(chunk!=nullptr,"resident light fixture");
            chunk->set_sky_light(p.x-c.x*Config::chunk_size,p.y-c.y*Config::chunk_height,p.z-c.z*Config::chunk_size,15);
            ck(Farming_Rules::can_grow(w.get_packed_light_world(p.x,p.y,p.z)),"bright stem fixture");
            garden.plant(p,crop);
            garden.update(40.f,w,changed,false,[&](V q){return q==fruit_pos;});
            ck(get(fruit_pos)==B::Air,"blocked fruit cell refused");
            garden.update(5.f,w,changed);
            ck(get(fruit_pos)==Crop_Manager::fruit_of(crop),"mature stem grows fruit on new soil");
            set(fruit_pos,B::Air);set(p,B::Air);
        }
    }
    std::cout<<"PASS four mature-stem/new soil combinations and blocking; coarse dirt and podzol support/water loss; wet placement, saved partial timer, growth to3, manual stack, water-loss 4 exact drops, no duplicates\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
