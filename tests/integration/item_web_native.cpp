// Real chunk residency and entity physics, independent of graphics hardware.
#include "physics/Mob_Web_Contact.h"
#include "entities/items/Dropped_Item.h"
#include <sstream>
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;
using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh fixture");
    World_File file(root/"world.json");World_Settings s;s.name="Mob webs";s.seed=12345;s.generation_algorithm=9;ck(file.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",12345,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid blocks;
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){
        blocks.set(x,5,z,B::Stone);
        if(x>=2&&x<=28&&z>=2&&z<=28)for(int y=6;y<=8;++y)blocks.set(x,y,z,Web_Contact::block);
    }
    blocks.set(1,9,1,B::Stone);blocks.set(1,7,1,Web_Contact::block);
    // Four closed wells prevent random walking from leaving the web fixture.
    for(int x:{5,11,17,23,27})for(int y=6;y<19;++y)for(auto d:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})blocks.set(x+d.x,y,12+d.y,B::Stone);
    ck(file.save_chunk(0,0,0,g->get_storage_key(),blocks)&&file.flush_chunks(g->get_storage_key()),"saved resident grid");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(16.5f,10.f,12.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,0,0)&&w.get_block_world(5,8,12)==Web_Contact::block,"resident web");
    Dropped_Item_Manager web,dry;
    web.spawn({B::Dirt,3},{5.5f,12.f,16.5f},{0,-12.f,0},0.f);
    dry.spawn({B::Stone,2},{1.5f,12.f,16.5f},{0,-12.f,0},0.f);
    auto step=[&](Dropped_Item_Manager& m){m.update(.05f,w,{0,240,0},1.8f,nullptr,{});};
    for(int i=0;i<40;++i){step(web);step(dry);}
    const float yw=web.get_items().at(0).position.y,yd=dry.get_items().at(0).position.y;
    std::cout<<"at 2s web="<<yw<<" dry="<<yd<<'\n';
    ck(yw>7.f&&yw<9.f&&yd<6.05f,"fall captured rather than going through");
    std::ostringstream save;web.save(save);Dropped_Item_Manager loaded;std::istringstream restore(save.str());ck(loaded.load(restore),"restore held item");
    ck(loaded.get_items().at(0).stack.count==3&&loaded.get_items().at(0).position==web.get_items().at(0).position,"exact persisted item");
    for(int i=0;i<20;++i)step(loaded);
    ck(loaded.get_items().at(0).position.y>6.1f,"continued slow descent after reload");
    for(int y=6;y<=8;++y)ck(w.set_block_world(5,y,16,B::Air),"clear web");
    for(int i=0;i<20;++i)step(loaded);
    ck(loaded.get_items().at(0).position.y<6.05f&&loaded.get_items().at(0).stack.count==3,"normal fall after breaking web; no duplication");
    Dropped_Item_Manager drag_web,drag_dry;
    drag_web.spawn({B::Dirt,1},{8.5f,7.f,16.5f},{0,0,4},0);
    drag_dry.spawn({B::Dirt,1},{1.5f,7.f,16.5f},{0,0,4},0);
    step(drag_web);step(drag_dry);
    const float dxw=drag_web.get_items().at(0).position.z-16.5f,dxd=drag_dry.get_items().at(0).position.z-16.5f;
    std::cout<<"horizontal web="<<dxw<<" dry="<<dxd<<'\n';
    ck(dxd>.19f&&std::abs(dxw-dxd*.25f)<.001f,"ordinary horizontal web drag");
    std::cout<<"PASS native dropped items caught, slowed, restored and released\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
