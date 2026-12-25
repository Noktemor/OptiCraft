#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Bed_Mechanics.h"
#include "entities/items/Dropped_Item.h"
#include "physics/Tnt_Queue.h"
#include "physics/Falling_Blocks.h"
#include <filesystem>
#include <chrono>
#include <thread>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char** argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path path(argv[1]);ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"fresh fixture");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="nether";
    World_File file(path/"world.json");ck(file.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Nether);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    const auto key=g->get_storage_key();Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=16;++y)b.set(x,y,z,B::Stone);
    b.set(16,17,13,B(420));b.set_meta(16,17,13,Block_Meta::facing_north|Bed_Mechanics::kHead);
    b.set(17,17,13,B::Dirt);ck(file.save_chunk(0,0,0,key,b)&&file.flush_chunks(key),"arena");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_vertical_radius(1);
    const auto until=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){w.update_player_position(16.5f,17.f,16.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,0,0),"exact section");
    Block_Interaction blast;Dropped_Item_Manager drops;Tnt_Queue queue;Falling_Blocks falling;
    const auto detonate=[&]{return blast.explode({16,17,13},5.f,w,drops,queue,falling,10,true);};
    ck(!detonate()&&w.get_block_world(16,17,13)==B(420)&&w.get_block_world(17,17,13)==B::Dirt&&drops.size()==0,"incomplete pair no partial edits or drops");
    ck(w.set_block_world(16,17,14,B(420),Block_Meta::facing_north|Bed_Mechanics::kHead),"invalid companion");
    ck(!detonate()&&w.get_block_world(16,17,14)==B(420)&&drops.size()==0,"wrong metadata rejected");
    ck(w.set_block_world(16,17,14,B(420),Block_Meta::facing_north),"correct companion");
    ck(detonate(),"admitted exact pair");
    ck(w.get_block_world(16,17,13)==B::Air&&w.get_block_world(16,17,14)==B::Air&&w.get_block_world(17,17,13)==B::Air,"pair and affected block removed");
    for(const auto& item:drops.get_items())ck(!Bed_Mechanics::is_bed(item.stack.type),"source cannot drop");
    std::cout<<"PASS incomplete and wrong metadata reject unchanged, valid pair consumed, no source bed drop.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
