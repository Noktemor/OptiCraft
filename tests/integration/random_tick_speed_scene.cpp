#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Sapling_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <chrono>
#include <thread>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace G=World_Game_Rules;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static const std::string crops="10 7 10 0 5.9 8\nF 10 6 10 7 2 0\nR 14 7 8 239\nC 20 7 8 239\nM 12 7 8 0.05\nQ 16 15 20\n";
static void seed_grid(Chunk_Block_Grid& c){
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)c.set(x,y,z,B::Stone);
    c.set(10,6,10,B::Farmland_Wet);c.set(10,7,10,B::Wheat_Crop_2);c.set(11,6,10,B::Water);
    c.set(14,6,8,B::Sand);c.set(14,7,8,B::Reed);c.set(15,6,8,B::Water);
    c.set(20,6,8,B::Sand);c.set(20,7,8,B::Cactus);
    c.set(12,7,8,B::Composter);c.set_meta(12,7,8,7);
    c.set(16,15,20,B::Oak_Leaf);
    c.set(8,6,22,B::Dirt);c.set(8,7,22,B::Oak_Sapling);
}
static void native(const std::filesystem::path& root){
    ck(std::filesystem::create_directory(root),"fresh native");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    for(unsigned v:{3u,0u,1u,30u,4096u}){s.game_rules.random_tick_speed=v;ck(f.save(s),"save speed");World_Settings r;ck(f.load(r)&&r.game_rules.random_tick_speed==v,"exact saved speed");}
    s.game_rules.random_tick_speed=4097;ck(!f.save(s),"invalid speed rejected");
    s.game_rules.random_tick_speed=3;ck(f.save(s),"legacy/default");
    ck(G::growth_scale(0)==0.f&&G::growth_scale(3)==1.f&&G::growth_scale(30)==10.f,"scale");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;seed_grid(c);ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"section");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(2);
    for(int i=0;i<2000&&(!w.is_chunk_loaded(0,0,0)||!w.light_stable_for_simulation());++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    Crop_Manager m;m.deserialize(crops);Sapling_Manager sapling;sapling.deserialize("8 7 22 1 1 1 128\n");
    Dropped_Item_Manager drops;std::vector<glm::ivec3> changed;
    auto at=[&](int x,int y,int z){return w.get_block_world(x,y,z);};
    m.update(2.f,w,changed,false,{},0.f);m.tick_stack_plants(2.f,w,drops,changed,0.f);m.tick_leaf_decay(0.f,w,drops,changed);sapling.update(0.f,w,changed);
    ck(at(10,7,10)==B::Wheat_Crop_2&&at(14,8,8)==B::Air&&at(20,8,8)==B::Air&&at(16,15,20)==B::Oak_Leaf&&at(8,7,22)==B::Oak_Sapling,"all growth paused");
    ck(w.get_block_meta_world(12,7,8)==8,"scheduled composter independent of growth");
    // Unrelated support updates still remove invalid plants under a zero rate.
    ck(w.set_block_world(15,6,8,B::Air),"remove reed water");
    m.tick_stack_plants(.2f,w,drops,changed,0.f);ck(at(14,7,8)==B::Air,"paused growth does not retain unsupported reed");
    m.update(.01f,w,changed,false,{},1.f);ck(at(10,7,10)==B::Wheat_Crop_2,"normal growth below threshold");
    m.update(.1f,w,changed,false,{},10.f);m.tick_stack_plants(.2f,w,drops,changed,10.f);
    ck(at(10,7,10)==B::Wheat_Crop_3&&at(20,8,8)==B::Cactus,"accelerated crop and cactus");
    m.tick_leaf_decay(.3f,w,drops,changed);ck(at(16,15,20)==B::Air,"leaf decay resumes");
    sapling.update(1.f,w,changed);ck(at(8,7,22)!=B::Oak_Sapling,"tree growth resumes");
    std::cout<<"PASS saved numeric rule, paused crop/stack/leaf/tree, accelerated growth and independent composter/support.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    if(mode=="native"){native(root);return 0;}
    World_File f(root/"world.json");World_Settings s;World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    if(mode.starts_with("verify")){
        const bool paused=mode=="verify-paused";ck(f.load(s)&&s.game_rules.random_tick_speed==(paused?0u:60u),"numeric value persisted");
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"saved section");
        ck(b.get(10,7,10)==(paused?B::Wheat_Crop_2:B::Wheat_Crop_3),"wheat exact");
        std::cerr<<"stack IDs "<<int(b.get(14,7,8))<<" "<<int(b.get(14,8,8))<<" "<<int(b.get(20,7,8))<<" "<<int(b.get(20,8,8))<<" expected "<<int(B::Reed)<<" "<<int(B::Cactus)<<" water "<<int(b.get(15,6,8))<<"\n";ck(b.get(14,7,8)==B::Reed&&b.get(20,7,8)==B::Cactus,"stack base supported");ck(b.get(14,8,8)==(paused?B::Air:B::Reed)&&b.get(20,8,8)==(paused?B::Air:B::Cactus),"live stack growth");
        ck(b.get_meta(12,7,8)==8,"scheduled composter finished at both rates");
        if(paused)ck(b.get(16,15,20)==B::Oak_Leaf,"live decay paused");
        std::cout<<"PASS game saved growth rate "<<s.game_rules.random_tick_speed<<" wheat/stack/composter.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh seed");
    s.name="Random tick speed";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=14.5f;s.game_rules.random_tick_speed=0;s.game_rules.set(G::Rule::Mob_Spawning,false);
    ck(f.save(s),"settings");Chunk_Block_Grid c;seed_grid(c);ck(f.save_chunk(0,0,0,key,c)&&f.flush_chunks(key),"section");
    std::ofstream out(root/"crops_superflat.txt");out<<crops;ck(bool(out),"seed crop timers");
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
